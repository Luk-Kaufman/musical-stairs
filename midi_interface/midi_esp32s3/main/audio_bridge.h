#pragma once

// System Headers
#include <stdint.h>

// Initialize wireless audio forwarding after ESP-NOW starts and before sensor callbacks
// Invalid or missing receiver configuration disables this bridge without stopping USB MIDI
void audio_bridge_init(void);

// Update the latest stair state without blocking; safe from the ESP-NOW receive callback
void audio_bridge_forward(uint8_t stair, uint8_t velocity);
