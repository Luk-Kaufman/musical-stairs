#pragma once

// Dillon Tryhorn 2026

// Select the Casio tone using the CT-S190 tone list, not its displayed tone number
// Bank 0 and program 0 select GM PIANO 1; bank 2 and program 0 select Stereo Grand Piano
// Tone-list reference: https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf#page=40
#define STAIR_MIDI_BANK 0
#define STAIR_MIDI_PROGRAM 0

// Set to 0 for a Casio-only installation
#define STAIR_AUDIO_BRIDGE_ENABLED 1

// Use the audio ESP32's printed Wi-Fi station MAC, for example AA:BB:CC:DD:EE:FF
// An empty or invalid address disables audio forwarding while Casio playback continues
#define STAIR_AUDIO_RECEIVER_MAC "C8:85:41:2C:8B:14"

_Static_assert(STAIR_MIDI_BANK >= 0 && STAIR_MIDI_BANK <= 127,
               "Casio bank must be a MIDI value from 0 through 127");
_Static_assert(STAIR_MIDI_PROGRAM >= 0 && STAIR_MIDI_PROGRAM <= 127,
               "Casio program must be a MIDI value from 0 through 127");
_Static_assert(STAIR_AUDIO_BRIDGE_ENABLED == 0 || STAIR_AUDIO_BRIDGE_ENABLED == 1,
               "Set the audio bridge to 0 or 1");
