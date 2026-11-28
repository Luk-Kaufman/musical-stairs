// This C++ File's Header
#include "speaker_bluetooth.h"

// System Headers
#include <assert.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// 3rd Party Headers
#include "BluetoothA2DPSource.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Project Headers
#include "audio_config.h"

// Dillon Tryhorn 2026

static const char *TAG = "speaker_bt";
static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t readiness_worker;
static void (*set_audio_ready)(bool);
static bool connected, streaming, peer_selected, have_address;
static uint32_t reset_generation;
static esp_bd_addr_t selected_peer;
static size_t pin_length;

// Parse Bluetooth address syntax without applying Wi-Fi station-address restrictions
static bool parse_address(const char *text, esp_bd_addr_t address)
{
    if (strlen(text) != 17)
    {
        return false;
    }
    for (int i = 0; i < ESP_BD_ADDR_LEN; ++i)
    {
        int value = 0;
        for (int j = 0; j < 2; ++j)
        {
            unsigned char digit = (unsigned char)text[i * 3 + j];
            if (!isxdigit(digit))
            {
                return false;
            }
            value = value * 16 + (isdigit(digit) ? digit - '0' : tolower(digit) - 'a' + 10);
        }
        address[i] = (uint8_t)value;
        if (i < 5 && text[i * 3 + 2] != ':')
        {
            return false;
        }
    }
    return true;
}

// Check pairing requests against the explicitly configured or discovered target
static bool is_selected_peer(const uint8_t *address)
{
    portENTER_CRITICAL(&state_lock);
    bool accepted = peer_selected && memcmp(address, selected_peer, ESP_BD_ADDR_LEN) == 0;
    portEXIT_CRITICAL(&state_lock);
    return accepted;
}

// Reference: https://github.com/pschatzmann/ESP32-A2DP/blob/v1.8.12/src/BluetoothA2DPSource.cpp
// Keep library discovery and reconnect logic while restricting saved peers and pairing
class StairBluetoothSource : public BluetoothA2DPSource
{
protected:
    // Preserve reconnect permission without restoring a previous speaker from NVS
    bool get_last_connection() override
    {
        return true;
    }

    // Reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/bluetooth/esp_gap_bt.html
    // Answer pairing requests only for the selected speaker with the complete configured PIN
    void app_gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) override
    {
        if (event == ESP_BT_GAP_PIN_REQ_EVT)
        {
            esp_bt_pin_code_t pin = {0};
            memcpy(pin, STAIR_SPEAKER_PIN, pin_length);
            bool accepted = is_selected_peer(param->pin_req.bda) &&
                            (!param->pin_req.min_16_digit || pin_length == 16);
            ESP_ERROR_CHECK(esp_bt_gap_pin_reply(param->pin_req.bda, accepted,
                                               (uint8_t)pin_length, pin));
        }
        else if (event == ESP_BT_GAP_CFM_REQ_EVT)
        {
            ESP_ERROR_CHECK(esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda,
                                                       is_selected_peer(param->cfm_req.bda)));
        }
        else if (event == ESP_BT_GAP_KEY_REQ_EVT)
        {
            // This source has no keypad for entering a Secure Simple Pairing passkey
            ESP_ERROR_CHECK(esp_bt_gap_ssp_passkey_reply(param->key_req.bda, false, 0));
        }
        else
        {
            BluetoothA2DPSource::app_gap_callback(event, param);
        }
    }
};

static StairBluetoothSource source;
static A2DPNoVolumeControl unchanged_pcm;

// Select exact names or the fixed address; empty identifiers only log discovery
static bool found_speaker(const char *name, esp_bd_addr_t address, int rssi)
{
    ESP_LOGI(TAG, "Found %02X:%02X:%02X:%02X:%02X:%02X name=\"%s\" RSSI=%d",
             address[0], address[1], address[2], address[3], address[4], address[5],
             name != NULL ? name : "", rssi);
    bool accepted = have_address ? is_selected_peer(address) :
                    (name != NULL && STAIR_SPEAKER_NAME[0] != '\0' &&
                     strcmp(name, STAIR_SPEAKER_NAME) == 0);
    if (accepted)
    {
        portENTER_CRITICAL(&state_lock);
        memcpy(selected_peer, address, ESP_BD_ADDR_LEN);
        peer_selected = true;
        portEXIT_CRITICAL(&state_lock);
        // Rearm reconnects after the library exhausts direct retries and falls back to discovery
        source.set_auto_reconnect(true, 3);
    }
    return accepted;
}

// Clear streaming on a lost or new connection without calling the synth from Bluetooth tasks
static void connection_changed(esp_a2d_connection_state_t state, void *arg)
{
    (void)arg;
    portENTER_CRITICAL(&state_lock);
    bool next_connected = state == ESP_A2D_CONNECTION_STATE_CONNECTED;
    if (!next_connected || !connected)
    {
        streaming = false;
        ++reset_generation;
    }
    connected = next_connected;
    portEXIT_CRITICAL(&state_lock);
    xTaskNotifyGive(readiness_worker);
}

// Retain a suspension generation even if streaming resumes before the worker wakes
static void audio_changed(esp_a2d_audio_state_t state, void *arg)
{
    (void)arg;
    portENTER_CRITICAL(&state_lock);
    streaming = connected && state == ESP_A2D_AUDIO_STATE_STARTED;
    if (!streaming)
    {
        ++reset_generation;
    }
    portEXIT_CRITICAL(&state_lock);
    xTaskNotifyGive(readiness_worker);
}

// Publish readiness outside Bluetooth callbacks and preserve coalesced stop/start transitions
static void publish_readiness(void *arg)
{
    (void)arg;
    bool published = false;
    uint32_t generation = 0;
    while (true)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        portENTER_CRITICAL(&state_lock);
        bool ready = connected && streaming;
        uint32_t current_generation = reset_generation;
        portEXIT_CRITICAL(&state_lock);
        if (published && current_generation != generation)
        {
            set_audio_ready(false);
            published = false;
            ESP_LOGI(TAG, "Speaker audio stopped/suspended");
        }
        if (ready != published)
        {
            set_audio_ready(ready);
            published = ready;
            ESP_LOGI(TAG, "Speaker audio %s", ready ? "ready" : "stopped/suspended");
        }
        generation = current_generation;
    }
}

// Reference: https://github.com/pschatzmann/ESP32-A2DP/wiki/Espressif-IDF-as-a-Component
// Reference: https://github.com/pschatzmann/ESP32-A2DP/blob/v1.8.12/src/BluetoothA2DPSource.h
// Configure the native source and let the library own Bluetooth startup and reconnects
void speaker_bluetooth_start(esp_a2d_source_data_cb_t audio_callback,
                             void (*ready_callback)(bool))
{
    assert(audio_callback != NULL && ready_callback != NULL);
    pin_length = strlen(STAIR_SPEAKER_PIN);
    if (pin_length == 0 || pin_length > 16 ||
        strspn(STAIR_SPEAKER_PIN, "0123456789") != pin_length)
    {
        ESP_LOGE(TAG, "Configure a legacy speaker PIN containing 1-16 digits");
        abort();
    }
    have_address = STAIR_SPEAKER_ADDRESS[0] != '\0';
    if (have_address && !parse_address(STAIR_SPEAKER_ADDRESS, selected_peer))
    {
        ESP_LOGE(TAG, "Speaker address must have format AA:BB:CC:DD:EE:FF");
        abort();
    }
    peer_selected = have_address;
    set_audio_ready = ready_callback;
    set_audio_ready(false);
    ESP_ERROR_CHECK(xTaskCreate(publish_readiness, "speaker_ready", 3072, NULL, 4,
                               &readiness_worker) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

    // Preserve raw PCM, including the stack's negative-length flush callback
    source.set_data_callback(audio_callback);
    source.set_volume_control(&unchanged_pcm);
    source.set_ssid_callback(found_speaker);
    source.set_on_connection_state_changed(connection_changed);
    source.set_on_audio_state_changed(audio_changed);
    source.set_local_name("Musical Stairs Audio");
    source.set_task_core(0);
    source.set_task_priority(5);
    source.set_event_queue_size(32);
    source.set_event_stack_size(4096);
    source.set_ssp_enabled(true);
    source.set_reset_ble(false);
    if (have_address)
    {
        source.set_auto_reconnect(selected_peer, 3);
    }
    else
    {
        bool select_by_name = STAIR_SPEAKER_NAME[0] != '\0';
        source.set_auto_reconnect(select_by_name, 3);
        if (!select_by_name)
        {
            ESP_LOGW(TAG, "Scan only: configure speaker name or address in main/audio_config.h to connect");
        }
    }
    source.start();

    // Restrict incoming connections and restore keypad-free pairing before delayed discovery
    source.set_connectable(false);
    esp_bt_io_cap_t capability = ESP_BT_IO_CAP_NONE;
    ESP_ERROR_CHECK(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &capability, sizeof(capability)));
}
