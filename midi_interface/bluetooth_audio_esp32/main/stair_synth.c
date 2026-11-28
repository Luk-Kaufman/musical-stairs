// This C File's Header
#include "stair_synth.h"

// System Headers
#include <math.h>
#include <string.h>

// Project Headers
#include "../../midi_esp32s3/main/stair_player.h"

// Dillon Tryhorn 2026

_Static_assert(STAIR_COUNT == STAIR_SYNTH_VOICES,
               "Update the audio voice count when changing the stair mapping");

#define NOTE_FRAMES ((uint32_t)NOTE_DURATION_MS * STAIR_SYNTH_SAMPLE_RATE / 1000)
#define ATTACK_FRAMES (STAIR_SYNTH_SAMPLE_RATE * 5 / 1000)
#define RELEASE_FRAMES (STAIR_SYNTH_SAMPLE_RATE * 50 / 1000)
// Even eight full-velocity voices cannot exceed 24,000, below the PCM limit
#define VOICE_PEAK 3000

// Initialize the sine table and pitch increments for the stair notes
void stair_synth_init(stair_synth_t *synth)
{
    if (synth == NULL)
    {
        return;
    }
    memset(synth, 0, sizeof(*synth));
    // Precompute the wave table used by the integer rendering loop
    for (size_t i = 0; i < STAIR_SYNTH_WAVE_SIZE; ++i)
    {
        synth->sine[i] = (int16_t)(32767.0 * sin(6.283185307179586 * i /
                                              STAIR_SYNTH_WAVE_SIZE));
    }
    // Convert each mapped MIDI note into a fixed-point phase increment
    for (size_t i = 0; i < STAIR_SYNTH_VOICES; ++i)
    {
        double hz = 440.0 * pow(2.0, ((int)stair_notes[i] - 69) / 12.0);
        synth->phase_step[i] = (uint32_t)(hz * 4294967296.0 / STAIR_SYNTH_SAMPLE_RATE);
    }
}

// Clear active voices and held stairs without rebuilding the oscillator tables
void stair_synth_reset(stair_synth_t *synth)
{
    if (synth != NULL)
    {
        memset(synth->voices, 0, sizeof(synth->voices));
        memset(synth->stair_down, 0, sizeof(synth->stair_down));
    }
}

// Start one timed voice per press and rearm the stair when released
void stair_synth_event(stair_synth_t *synth, uint8_t stair, uint8_t velocity)
{
    if (synth == NULL || stair >= STAIR_SYNTH_VOICES || velocity > 127)
    {
        return;
    }
    if (velocity == 0)
    {
        // Releasing a stair rearms it; its 500 ms note continues ringing
        synth->stair_down[stair] = false;
        return;
    }
    // Ignore repeated pressed states until the stair is released
    if (synth->stair_down[stair])
    {
        return;
    }
    synth->stair_down[stair] = true;
    // A new footstep on the same stair replaces its previous ringing voice
    synth->voices[stair] = (stair_synth_voice_t){.velocity = velocity, .active = true};
}

// Render one voice sample with attack, decay, and release shaping
static int32_t render_voice(stair_synth_t *synth, size_t stair)
{
    stair_synth_voice_t *voice = &synth->voices[stair];
    if (!voice->active)
    {
        return 0;
    }

    // Shape each timed note with a short attack and a fading release
    uint32_t remaining = NOTE_FRAMES - voice->age;
    int32_t attack = voice->age < ATTACK_FRAMES ?
        (int32_t)(voice->age * 32767 / ATTACK_FRAMES) : 32767;
    int32_t release = remaining < RELEASE_FRAMES ?
        (int32_t)(remaining * 32767 / RELEASE_FRAMES) : 32767;
    int32_t decay = (int32_t)(remaining * 32767 / NOTE_FRAMES);
    int32_t envelope = attack * decay / 32767;
    envelope = envelope * release / 32767;

    // A fundamental and two softer harmonics give a simple keyboard-like tone
    // All oscillator and envelope work in this hot loop is integer arithmetic
    int32_t wave = 8 * synth->sine[voice->phase >> 24] +
                   2 * synth->sine[(voice->phase * 2U) >> 24] +
                       synth->sine[(voice->phase * 3U) >> 24];
    wave /= 11;
    int32_t amplitude = VOICE_PEAK * voice->velocity / 127;
    int32_t sample = wave * amplitude / 32767;
    sample = sample * envelope / 32767;

    // Advance the oscillator and stop the voice at its timed-note deadline
    voice->phase += synth->phase_step[stair];
    if (++voice->age >= NOTE_FRAMES)
    {
        voice->active = false;
    }
    return sample;
}

// Mix active voices into interleaved stereo PCM and zero any trailing bytes
void stair_synth_render(stair_synth_t *synth, uint8_t *pcm, size_t bytes)
{
    if (pcm == NULL)
    {
        return;
    }
    // Leave silence for missing synth state and incomplete stereo frames
    memset(pcm, 0, bytes);
    if (synth == NULL)
    {
        return;
    }
    // Mix every stair into matching little-endian left and right samples
    for (size_t frame = 0; frame < bytes / 4; ++frame)
    {
        int32_t mixed = 0;
        for (size_t stair = 0; stair < STAIR_SYNTH_VOICES; ++stair)
        {
            mixed += render_voice(synth, stair);
        }
        uint16_t sample = (uint16_t)(int16_t)mixed;
        size_t offset = frame * 4;
        pcm[offset] = pcm[offset + 2] = (uint8_t)sample;
        pcm[offset + 1] = pcm[offset + 3] = (uint8_t)(sample >> 8);
    }
}
