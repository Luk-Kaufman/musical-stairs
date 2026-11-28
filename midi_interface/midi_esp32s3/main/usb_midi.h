#pragma once

// System Headers
#include <stdbool.h>
#include <stdint.h>

// Dillon Tryhorn 2026

void usb_midi_init(void);
void usb_midi_poll(void);
bool usb_midi_ready(void);

// Submit one MIDI channel message (including Note On/Off and Program Change)
bool usb_midi_send(uint8_t status, uint8_t data1, uint8_t data2);
