#pragma once

// Project Headers
#include "stair_audio_protocol.h"

// Dillon Tryhorn 2026

// Distinguish rejected traffic from quiet synchronization and live stair updates
enum
{
    STAIR_AUDIO_REJECTED = 0,
    STAIR_AUDIO_BASELINE = 1,
    STAIR_AUDIO_UPDATED = 2,
};

// Reinitialize after a lost radio link or a Bluetooth streaming transition
typedef struct
{
    bool live;
    bool playing;
    uint32_t session;
    uint32_t retired_session;
    uint32_t sequence;
    uint32_t presses[STAIR_AUDIO_STAIR_COUNT];
} stair_audio_receiver_t;

// Accept newer sequence numbers across uint32 wrap while rejecting old retries
static inline bool stair_audio_sequence_newer(uint32_t next, uint32_t previous)
{
    uint32_t difference = next - previous;
    return difference != 0 && difference < UINT32_C(0x80000000);
}

// Recover the latest press per stair without replaying duplicate or stale packets
// Establish a silent baseline after startup, reboot, link recovery, or streaming changes
// Project-specific recovery for the delivery limitations described by ESP-NOW
// https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html#send-esp-now-data
static inline int stair_audio_receive(stair_audio_receiver_t *receiver,
                                     const stair_audio_packet_t *packet,
                                     bool playback_ready,
                                     uint8_t triggers[STAIR_AUDIO_STAIR_COUNT])
{
    if (receiver == NULL || triggers == NULL)
    {
        return STAIR_AUDIO_REJECTED;
    }
    memset(triggers, 0, STAIR_AUDIO_STAIR_COUNT);
    if (!stair_audio_packet_valid(packet))
    {
        return STAIR_AUDIO_REJECTED;
    }
    bool same_session = receiver->live && packet->session == receiver->session;
    // Ignore duplicate retries, reordered snapshots, and the previous boot session
    if ((same_session && !stair_audio_sequence_newer(packet->sequence, receiver->sequence)) ||
        (receiver->live && !same_session && packet->session == receiver->retired_session))
    {
        return STAIR_AUDIO_REJECTED;
    }
    bool baseline = !same_session || !playback_ready || !receiver->playing;
    if (receiver->live && !same_session)
    {
        receiver->retired_session = receiver->session;
    }
    for (unsigned stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
    {
        // A counter change recovers a press even if its release arrived first
        if (!baseline && packet->presses[stair] != receiver->presses[stair])
        {
            triggers[stair] = packet->velocity[stair];
        }
        receiver->presses[stair] = packet->presses[stair];
    }
    receiver->live = true;
    receiver->playing = playback_ready;
    receiver->session = packet->session;
    receiver->sequence = packet->sequence;
    return baseline ? STAIR_AUDIO_BASELINE : STAIR_AUDIO_UPDATED;
}
