#pragma once

// System Headers
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Dillon Tryhorn 2026

#define STAIR_SYNTH_SAMPLE_RATE 44100
#define STAIR_SYNTH_VOICES 8
#define STAIR_SYNTH_WAVE_SIZE 256

// Track oscillator position, playback age, and velocity for one stair
typedef struct
{
    uint32_t phase;
    uint32_t age;
    uint8_t velocity;
    bool active;
} stair_synth_voice_t;

// Keep about 700 bytes of playback state under one caller
// Serialize event, reset, and render calls
typedef struct
{
    int16_t sine[STAIR_SYNTH_WAVE_SIZE];
    uint32_t phase_step[STAIR_SYNTH_VOICES];
    stair_synth_voice_t voices[STAIR_SYNTH_VOICES];
    bool stair_down[STAIR_SYNTH_VOICES];
} stair_synth_t;

// Build the sine table and pitch increments for the configured stair notes
void stair_synth_init(stair_synth_t *synth);

// Clear active notes and held stairs while keeping the oscillator tables
void stair_synth_reset(stair_synth_t *synth);

// Apply a stair press or release; velocity zero rearms the next press
void stair_synth_event(stair_synth_t *synth, uint8_t stair, uint8_t velocity);

// Render signed 16-bit little-endian stereo at 44.1 kHz; the buffer may be unaligned
// Advance playback for complete frames and zero any trailing 1-3 bytes
void stair_synth_render(stair_synth_t *synth, uint8_t *pcm, size_t bytes);
