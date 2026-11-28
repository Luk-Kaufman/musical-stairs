idf_component_register(SRCS "midi_interface.c" "usb_midi.c" "audio_bridge.c"
                       INCLUDE_DIRS "." "../../common"
                       PRIV_REQUIRES esp_wifi esp_event esp_netif esp_timer esp_hw_support nvs_flash usb)
