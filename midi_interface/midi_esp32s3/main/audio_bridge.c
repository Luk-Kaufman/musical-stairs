// This C File's Header
#include "audio_bridge.h"

// System Headers
#include <stdbool.h>
#include <string.h>

// 3rd Party Headers
#include "esp_log.h"
#include "esp_now.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// Project Headers
#include "midi_config.h"
#include "stair_audio_protocol.h"
#include "stair_message.h"

// Dillon Tryhorn 2026

#if STAIR_AUDIO_BRIDGE_ENABLED

#define AUDIO_BRIDGE_HEARTBEAT_US 250000
#define AUDIO_BRIDGE_SEND_ATTEMPTS 3
#define AUDIO_BRIDGE_RETRY_MS 20
#define AUDIO_BRIDGE_CALLBACK_TIMEOUT_MS 1000

static const char *TAG = "audio_bridge";
static QueueHandle_t send_results;
static TaskHandle_t audio_worker;
static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static stair_audio_packet_t latest_state;
static uint8_t receiver_mac[6];
static bool bridge_enabled;

// Disable forwarding without disturbing the shared sensor receiver or USB MIDI
static void disable_bridge(void)
{
    portENTER_CRITICAL(&state_lock);
    bridge_enabled = false;
    portEXIT_CRITICAL(&state_lock);
}

// Copy the send result without blocking or starting another transfer in Wi-Fi context
static void sent_packet(const esp_now_send_info_t *tx_info, esp_now_send_status_t status)
{
    // Ignore completions for any other ESP-NOW destination
    if (tx_info == NULL || tx_info->des_addr == NULL ||
        memcmp(tx_info->des_addr, receiver_mac, sizeof(receiver_mac)) != 0)
    {
        return;
    }
    xQueueOverwrite(send_results, &status);
}

// Send one snapshot with bounded retries while keeping its sequence unchanged
// Delivery/callback reference: MAC success is distinct from application acceptance
// https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html#send-esp-now-data
static bool send_snapshot(const stair_audio_packet_t *snapshot)
{
    uint8_t frame[STAIR_AUDIO_FRAME_SIZE];
    if (!stair_audio_encode(snapshot, frame))
    {
        ESP_LOGE(TAG, "Invalid audio snapshot; disabling wireless bridge");
        disable_bridge();
        return false;
    }

    int64_t started_at = esp_timer_get_time();
    // Keep only one ESP-NOW transfer pending so completion order stays unambiguous
    for (unsigned attempt = 0; attempt < AUDIO_BRIDGE_SEND_ATTEMPTS; ++attempt)
    {
        // Prefer a current full snapshot over retrying state older than one heartbeat
        if (attempt > 0 && esp_timer_get_time() - started_at >= AUDIO_BRIDGE_HEARTBEAT_US)
        {
            return true;
        }
        esp_err_t err = esp_now_send(receiver_mac, frame, sizeof(frame));
        if (err == ESP_OK)
        {
            esp_now_send_status_t status;
            if (xQueueReceive(send_results, &status,
                              pdMS_TO_TICKS(AUDIO_BRIDGE_CALLBACK_TIMEOUT_MS)) != pdTRUE)
            {
                // A late callback cannot identify its sequence, so stop sending until reboot
                disable_bridge();
                ESP_LOGE(TAG, "ESP-NOW send callback timed out; audio bridge disabled until reboot");
                return false;
            }
            if (status == ESP_NOW_SEND_SUCCESS)
            {
                return true;
            }
        }
        // Retry the same frame briefly, then let later full snapshots recover lost state
        if (attempt + 1 < AUDIO_BRIDGE_SEND_ATTEMPTS)
        {
            vTaskDelay(pdMS_TO_TICKS(AUDIO_BRIDGE_RETRY_MS));
        }
    }

    // A MAC completion does not confirm that Bluetooth playback accepted the snapshot
    static int64_t next_failure_log;
    int64_t now = esp_timer_get_time();
    if (now >= next_failure_log)
    {
        ESP_LOGW(TAG, "Audio snapshot MAC delivery failed after %d attempts; later snapshots will retry state",
                 AUDIO_BRIDGE_SEND_ATTEMPTS);
        next_failure_log = now + 5000000;
    }
    return true;
}

// Send the latest state after changes and repeat it with a fresh sequence every heartbeat
static void audio_bridge_task(void *arg)
{
    (void)arg;
    uint32_t sequence = 0;
    int64_t next_heartbeat = 0;
    while (true)
    {
        // Wake immediately for state changes and use finite waits for heartbeat scheduling
        int64_t now = esp_timer_get_time();
        int64_t remaining = next_heartbeat > now ? next_heartbeat - now : 0;
        TickType_t wait = pdMS_TO_TICKS((uint32_t)((remaining + 999) / 1000));
        if (remaining > 0 && wait == 0)
        {
            wait = 1;
        }
        uint32_t changed = ulTaskNotifyTake(pdTRUE, wait);
        now = esp_timer_get_time();
        portENTER_CRITICAL(&state_lock);
        bool enabled = bridge_enabled;
        stair_audio_packet_t snapshot = latest_state;
        portEXIT_CRITICAL(&state_lock);
        // Keep a timed-out bridge idle while retaining storage for any late callback
        if (!enabled)
        {
            next_heartbeat = now + AUDIO_BRIDGE_HEARTBEAT_US;
            continue;
        }
        if (changed == 0 && now < next_heartbeat)
        {
            continue;
        }

        // Persistent press counters recover brief press/release pairs between snapshots
        snapshot.sequence = ++sequence;
        next_heartbeat = now + AUDIO_BRIDGE_HEARTBEAT_US;
        send_snapshot(&snapshot);
    }
}

// Add the audio peer to the existing ESP-NOW radio and start its snapshot worker
// Peer setup API: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html#add-paired-device
// SDK example: https://github.com/espressif/esp-idf/tree/v6.1/examples/wifi/espnow
void audio_bridge_init(void)
{
    // Leave the shared radio untouched if the optional destination is missing or invalid
    if (!stair_audio_parse_mac(STAIR_AUDIO_RECEIVER_MAC, receiver_mac))
    {
        ESP_LOGW(TAG, "Configure a nonzero unicast audio receiver STA MAC to enable the ESP-NOW audio bridge");
        return;
    }
    esp_now_peer_info_t peer =
    {
        .channel = STAIR_WIFI_CHANNEL,
        .ifidx = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, receiver_mac, sizeof(receiver_mac));
    esp_err_t err = esp_now_add_peer(&peer);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Add audio receiver peer: %s; audio bridge disabled", esp_err_to_name(err));
        return;
    }

    // Create callback storage before registering it or allowing the worker to send
    send_results = xQueueCreate(1, sizeof(esp_now_send_status_t));
    if (send_results == NULL)
    {
        esp_now_del_peer(receiver_mac);
        ESP_LOGE(TAG, "Allocate audio send result queue failed; audio bridge disabled");
        return;
    }
    err = esp_now_register_send_cb(sent_packet);
    if (err != ESP_OK)
    {
        vQueueDelete(send_results);
        send_results = NULL;
        esp_now_del_peer(receiver_mac);
        ESP_LOGE(TAG, "Register audio send callback: %s; audio bridge disabled", esp_err_to_name(err));
        return;
    }

    // Keep a nonzero session across this boot and valid velocities for untouched stairs
    latest_state.session = esp_random();
    if (latest_state.session == 0)
    {
        latest_state.session = 1;
    }
    for (unsigned stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
    {
        latest_state.velocity[stair] = 100;
    }
    if (xTaskCreate(audio_bridge_task, "audio_bridge", 3072, NULL, 3, &audio_worker) != pdPASS)
    {
        disable_bridge();
        esp_now_unregister_send_cb();
        vQueueDelete(send_results);
        send_results = NULL;
        esp_now_del_peer(receiver_mac);
        ESP_LOGE(TAG, "Create audio snapshot worker failed; audio bridge disabled");
        return;
    }
    // Publish the worker only after its handle is available to sensor callbacks
    portENTER_CRITICAL(&state_lock);
    bridge_enabled = true;
    portEXIT_CRITICAL(&state_lock);
    xTaskNotifyGive(audio_worker);
    ESP_LOGI(TAG, "ESP-NOW audio receiver %s, shared sensor channel %d",
             STAIR_AUDIO_RECEIVER_MAC, STAIR_WIFI_CHANNEL);
}

#else

// Leave the existing ESP-NOW receiver unchanged when audio forwarding is disabled
void audio_bridge_init(void)
{
}

#endif

// Update the latest input state without sending or waiting in the sensor receive callback
void audio_bridge_forward(uint8_t stair, uint8_t velocity)
{
    // Validate sensor input even when the wireless audio bridge is disabled
    if (stair >= STAIR_AUDIO_STAIR_COUNT || velocity > 127)
    {
        return;
    }

#if STAIR_AUDIO_BRIDGE_ENABLED

    bool changed = false;
    portENTER_CRITICAL(&state_lock);
    if (bridge_enabled)
    {
        // Keep counter and held-state updates identical to the host-tested protocol
        changed = stair_audio_set_input(&latest_state, stair, velocity);
    }
    portEXIT_CRITICAL(&state_lock);
    if (changed)
    {
        xTaskNotifyGive(audio_worker);
    }

#endif
}
