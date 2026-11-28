#pragma once

// Dillon Tryhorn 2026

// Edit these settings, then rebuild and flash the Bluetooth audio ESP32

// Match the speaker's complete Bluetooth name, including letter case
#define STAIR_SPEAKER_NAME "SRS-XB13"

// Set AA:BB:CC:DD:EE:FF to select a specific speaker instead of matching its name
// Leave both speaker identifiers empty to scan and log nearby devices only
#define STAIR_SPEAKER_ADDRESS ""

// Supply 1-16 digits for speakers that request legacy PIN pairing
#define STAIR_SPEAKER_PIN "0000"

// Accept audio snapshots only from this ESP32-S3 Wi-Fi station MAC
// Copy its printed MIDI receiver MAC; leave empty to disable incoming commands
#define STAIR_AUDIO_SENDER_MAC "28:84:85:44:80:88"
