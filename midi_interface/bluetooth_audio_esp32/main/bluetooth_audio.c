// System Headers
#include <assert.h>
#include <stdatomic.h>
#include <string.h>

// 3rd Party Headers
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"

// Project Headers
#include "audio_config.h"
#include "speaker_bluetooth.h"
#include "stair_audio_protocol.h"
#include "stair_audio_receiver.h"
#include "stair_synth.h"
#include "../../midi_esp32s3/main/stair_message.h"

// Dillon Tryhorn 2026

#define AUDIO_EVENT_QUEUE_LENGTH 32
#define AUDIO_EVENT_MAX_AGE_US 250000
#define BRIDGE_TIMEOUT_US 1500000

// Copy a validated snapshot and its receive context out of the Wi-Fi callback
typedef struct
{
    stair_audio_packet_t packet;
    int64_t received_at;
    unsigned generation;
} audio_event_t;

static const char *TAG = "stair_audio";
static stair_synth_t synth;
static SemaphoreHandle_t synth_mutex;
static QueueHandle_t audio_events;
static atomic_uint audio_generation;
static atomic_bool flush_pending;
static atomic_bool queue_overflow;
static bool audio_ready; // Protected with synth_mutex, alongside all synth state
static uint8_t sender_mac[6];
static bool have_sender;

// Reset playback and invalidate queued radio snapshots when streaming changes
static void set_ready(bool ready)
{
    xSemaphoreTake(synth_mutex, portMAX_DELAY);
    audio_ready = ready;
    stair_synth_reset(&synth);
    // The receive worker drops queued snapshots and establishes a quiet baseline
    atomic_fetch_add(&audio_generation, 1);
    xSemaphoreGive(synth_mutex);
}

// Reference: https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/bluetooth/esp_a2dp.html
// Supply PCM to the Bluetooth stack without blocking its audio callback
static int32_t render_audio(uint8_t *pcm, int32_t bytes)
{
    // The stack requests a flush using len=-1. Never access that buffer
    if (bytes < 0)
    {
        atomic_store(&flush_pending, true);
        return 0;
    }
    if (pcm == NULL || bytes == 0)
    {
        return 0;
    }
    // No waiting, logging or allocation on the PCM callback path
    if (xSemaphoreTake(synth_mutex, 0) == pdTRUE)
    {
        // Apply a pending stack flush once the synth state is available
        if (atomic_exchange(&flush_pending, false))
        {
            stair_synth_reset(&synth);
        }
        if (audio_ready)
        {
            stair_synth_render(&synth, pcm, (size_t)bytes);
        }
        else
        {
            memset(pcm, 0, (size_t)bytes);
        }
        xSemaphoreGive(synth_mutex);
    }
    else
    {
        memset(pcm, 0, (size_t)bytes);
    }
    return bytes;
}

// Reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html
// Validate the configured sender and queue snapshots without delaying the Wi-Fi task
static void receive_snapshot(const esp_now_recv_info_t *info, const uint8_t *data, int length)
{
    // Accept commands only from the explicitly configured ESP32-S3 station address
    if (!have_sender || info == NULL || info->src_addr == NULL || data == NULL ||
        length != STAIR_AUDIO_FRAME_SIZE || memcmp(info->src_addr, sender_mac, sizeof(sender_mac)) != 0)
    {
        return;
    }
    audio_event_t event =
    {
        .received_at = esp_timer_get_time(),
        .generation = atomic_load(&audio_generation),
    };
    // Reject malformed frames before they enter the playback queue
    if (!stair_audio_decode(data, (size_t)length, &event.packet))
    {
        return;
    }
    // Recover in the worker if losing a snapshot makes the local state uncertain
    if (xQueueSend(audio_events, &event, 0) != pdTRUE)
    {
        atomic_store(&queue_overflow, true);
    }
}

// Reference: https://github.com/espressif/esp-idf/tree/v6.1/examples/wifi/espnow
// Start ESP-NOW on the existing stair channel without connecting to an access point
static void start_esp_now(void)
{
    have_sender = stair_audio_parse_mac(STAIR_AUDIO_SENDER_MAC, sender_mac);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-guides/coexist.html
    // Keep reception awake while leaving connectionless wake parameters at their defaults
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_channel(STAIR_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE));
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(receive_snapshot));

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, mac));
    ESP_LOGI(TAG, "Audio receiver MAC: " MACSTR ", Wi-Fi channel %d", MAC2STR(mac), STAIR_WIFI_CHANNEL);
    // Require a sender address before accepting any wireless audio commands
    if (have_sender)
    {
        ESP_LOGI(TAG, "Accepting ESP-NOW audio from S3 " MACSTR, MAC2STR(sender_mac));
    }
    else
    {
        ESP_LOGW(TAG, "Set STAIR_AUDIO_SENDER_MAC in main/audio_config.h to the S3 station MAC; "
                      "incoming audio commands are disabled");
    }
}

// Reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/system/freertos_idf.html
// Apply fresh radio snapshots and recover quietly after link or streaming changes
static void receive_audio(void *arg)
{
    (void)arg;
    stair_audio_receiver_t receiver = {0};
    unsigned generation = atomic_load(&audio_generation);
    int64_t last_received = 0;
    bool link_live = false;

    while (true)
    {
        audio_event_t event;
        bool received = xQueueReceive(audio_events, &event, pdMS_TO_TICKS(20)) == pdTRUE;
        bool became_online = false;
        bool timed_out = false;
        uint8_t triggers[STAIR_AUDIO_STAIR_COUNT] = {0};

        // Serialize receiver state and synth changes with the Bluetooth PCM callback
        xSemaphoreTake(synth_mutex, portMAX_DELAY);
        unsigned current_generation = atomic_load(&audio_generation);
        bool overflowed = atomic_exchange(&queue_overflow, false);
        // Discard queued footsteps after a streaming transition or queue overflow
        if (current_generation != generation || overflowed)
        {
            xQueueReset(audio_events);
            memset(&receiver, 0, sizeof(receiver));
            stair_synth_reset(&synth);
            generation = current_generation;
            last_received = 0;
            link_live = false;
            received = false;
        }

        int64_t now = esp_timer_get_time();
        // Expire the old link before a recovery packet can refresh its watchdog
        if (link_live && now - last_received > BRIDGE_TIMEOUT_US)
        {
            xQueueReset(audio_events);
            memset(&receiver, 0, sizeof(receiver));
            stair_synth_reset(&synth);
            last_received = 0;
            link_live = false;
            timed_out = true;
        }
        // Ignore stale radio work and any snapshot queued before the current stream
        if (received && event.generation == generation &&
            now - event.received_at <= AUDIO_EVENT_MAX_AGE_US)
        {
            int result = stair_audio_receive(&receiver, &event.packet, audio_ready, triggers);
            // Duplicate or reordered snapshots must not keep a broken link alive
            if (result != STAIR_AUDIO_REJECTED)
            {
                last_received = event.received_at;
                became_online = !link_live;
                link_live = true;
                // Establish a quiet baseline after startup, reconnect, or an S3 restart
                if (result == STAIR_AUDIO_BASELINE)
                {
                    stair_synth_reset(&synth);
                }
                for (uint8_t stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
                {
                    // Rearm before retriggering even when a complete press/release was missed
                    if (result == STAIR_AUDIO_UPDATED && audio_ready && triggers[stair] > 0)
                    {
                        stair_synth_event(&synth, stair, 0);
                        stair_synth_event(&synth, stair, triggers[stair]);
                    }
                    // Apply released state without shortening an already timed voice
                    if ((event.packet.pressed_mask & (1U << stair)) == 0)
                    {
                        stair_synth_event(&synth, stair, 0);
                    }
                }
            }
        }
        xSemaphoreGive(synth_mutex);

        // Keep logs outside the synth mutex so rendering can resume immediately
        if (overflowed)
        {
            ESP_LOGW(TAG, "ESP-NOW snapshot queue overflow; reset audio state and baseline");
        }
        if (became_online)
        {
            ESP_LOGI(TAG, "S3 ESP-NOW bridge online; synchronized audio baseline");
        }
        for (uint8_t stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
        {
            if (triggers[stair] > 0)
            {
                ESP_LOGI(TAG, "stair=%u velocity=%u", stair, triggers[stair]);
            }
        }
        if (timed_out)
        {
            ESP_LOGW(TAG, "S3 heartbeat lost; cleared voices and held stairs");
        }
    }
}

// Reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/storage/nvs_flash.html
// Initialize storage, synthesized audio, ESP-NOW reception, and Bluetooth playback
void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    // Erase and retry storage initialization when NVS cannot reuse its contents
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    // Serialize snapshot playback updates and Bluetooth rendering through one mutex
    synth_mutex = xSemaphoreCreateMutex();
    assert(synth_mutex != NULL);
    stair_synth_init(&synth);
    audio_events = xQueueCreate(AUDIO_EVENT_QUEUE_LENGTH, sizeof(audio_event_t));
    assert(audio_events != NULL);
    ESP_ERROR_CHECK(xTaskCreate(receive_audio, "stair_audio", 3072, NULL, 4, NULL)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    start_esp_now();
    speaker_bluetooth_start(render_audio, set_ready);
}
