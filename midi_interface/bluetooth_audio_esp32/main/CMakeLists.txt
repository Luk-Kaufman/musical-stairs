idf_component_register(SRCS "bluetooth_audio.c" "speaker_bluetooth.cpp" "stair_synth.c"
                       INCLUDE_DIRS "." "../../common"
                       PRIV_REQUIRES bt esp32_a2dp esp_wifi esp_event esp_netif esp_timer nvs_flash)
