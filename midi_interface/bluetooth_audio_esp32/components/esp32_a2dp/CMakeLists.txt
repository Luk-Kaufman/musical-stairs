# Build the pinned library's raw PCM source without Arduino, AudioTools, or I2S output
# Upstream API: https://github.com/pschatzmann/ESP32-A2DP/tree/v1.8.12
idf_component_register(SRCS "src/BluetoothA2DPCommon.cpp" "src/BluetoothA2DPSource.cpp"
                       INCLUDE_DIRS "src"
                       REQUIRES bt esp_common esp_ringbuf esp_system esp_timer freertos hal log nvs_flash)

# Keep feature flags identical in the library and every consumer of its C++ headers
target_compile_definitions(${COMPONENT_LIB} PUBLIC
                           A2DP_LEGACY_I2S_SUPPORT=0
                           A2DP_I2S_AUDIOTOOLS=0
                           A2DP_SPP_SUPPORT=0)
