#pragma once

// System Headers
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Dillon Tryhorn 2026

// Keep each ESP-NOW snapshot compatible with the 250-byte packet limit
// Transport limit reference: https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html#frame-format
// The snapshot layout and press-counter recovery are specific to this project
#define STAIR_AUDIO_FRAME_SIZE 54
#define STAIR_AUDIO_STAIR_COUNT 8
#define STAIR_AUDIO_PROTOCOL_VERSION 1

// Carry the latest held state and press history from one ESP32-S3 boot session
typedef struct
{
    uint32_t session;
    uint32_t sequence;
    uint8_t pressed_mask;
    uint8_t velocity[STAIR_AUDIO_STAIR_COUNT]; // Last nonzero velocity for each stair
    uint32_t presses[STAIR_AUDIO_STAIR_COUNT]; // Increment only on a new press
} stair_audio_packet_t;

// Record rising presses once while retaining history after a stair is released
static inline bool stair_audio_set_input(stair_audio_packet_t *packet, uint8_t stair,
                                        uint8_t velocity)
{
    if (packet == NULL || stair >= STAIR_AUDIO_STAIR_COUNT || velocity > 127)
    {
        return false;
    }
    uint8_t bit = (uint8_t)(1U << stair);
    bool changed = false;
    if (velocity != 0)
    {
        if ((packet->pressed_mask & bit) == 0)
        {
            ++packet->presses[stair];
            packet->pressed_mask |= bit;
            changed = true;
        }
        if (packet->velocity[stair] != velocity)
        {
            packet->velocity[stair] = velocity;
            changed = true;
        }
    }
    else if ((packet->pressed_mask & bit) != 0)
    {
        packet->pressed_mask &= (uint8_t)~bit;
        changed = true;
    }
    return changed;
}

// Parse an exact station MAC address without accepting multicast or empty peers
static inline bool stair_audio_parse_mac(const char *text, uint8_t address[6])
{
    if (text == NULL || address == NULL || strlen(text) != 17)
    {
        return false;
    }
    uint8_t decoded[6] = {0};
    bool nonzero = false;
    for (unsigned byte = 0; byte < 6; ++byte)
    {
        for (unsigned digit = 0; digit < 2; ++digit)
        {
            char value = text[byte * 3 + digit];
            unsigned nibble;
            if (value >= '0' && value <= '9')
            {
                nibble = (unsigned)(value - '0');
            }
            else if (value >= 'A' && value <= 'F')
            {
                nibble = (unsigned)(value - 'A' + 10);
            }
            else if (value >= 'a' && value <= 'f')
            {
                nibble = (unsigned)(value - 'a' + 10);
            }
            else
            {
                return false;
            }
            decoded[byte] = (uint8_t)(decoded[byte] * 16 + nibble);
        }
        if (byte < 5 && text[byte * 3 + 2] != ':')
        {
            return false;
        }
        nonzero = nonzero || decoded[byte] != 0;
    }
    if (!nonzero || (decoded[0] & 1) != 0)
    {
        return false;
    }
    memcpy(address, decoded, sizeof(decoded));
    return true;
}

// Check boot identity and the MIDI velocity ranges before accepting a snapshot
static inline bool stair_audio_packet_valid(const stair_audio_packet_t *packet)
{
    if (packet == NULL || packet->session == 0)
    {
        return false;
    }
    for (unsigned stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
    {
        if (packet->velocity[stair] > 127 ||
            (packet->velocity[stair] == 0 &&
             (packet->presses[stair] != 0 || (packet->pressed_mask & (1U << stair)) != 0)))
        {
            return false;
        }
    }
    return true;
}

// Calculate CRC-8 with polynomial 0x07, initial value 0, no reflection or final XOR
static inline uint8_t stair_audio_crc8(const uint8_t *bytes, size_t length)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < length; ++i)
    {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
        {
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80) ? 0x07 : 0));
        }
    }
    return crc;
}

// Write a little-endian counter without relying on C structure padding
static inline void stair_audio_write_u32(uint8_t *bytes, uint32_t value)
{
    for (unsigned byte = 0; byte < 4; ++byte)
    {
        bytes[byte] = (uint8_t)(value >> (byte * 8));
    }
}

// Read a little-endian counter from a possibly unaligned radio buffer
static inline uint32_t stair_audio_read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

// Encode one versioned ESP-NOW datagram with state, press counters, and a checksum
static inline bool stair_audio_encode(const stair_audio_packet_t *packet,
                                     uint8_t frame[STAIR_AUDIO_FRAME_SIZE])
{
    if (frame == NULL || !stair_audio_packet_valid(packet))
    {
        return false;
    }
    frame[0] = 0x53; // Musical stairs audio protocol identifier: SA
    frame[1] = 0x41;
    frame[2] = STAIR_AUDIO_PROTOCOL_VERSION;
    frame[3] = 1; // Full-state snapshot
    stair_audio_write_u32(frame + 4, packet->session);
    stair_audio_write_u32(frame + 8, packet->sequence);
    frame[12] = packet->pressed_mask;
    memcpy(frame + 13, packet->velocity, STAIR_AUDIO_STAIR_COUNT);
    for (unsigned stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
    {
        stair_audio_write_u32(frame + 21 + stair * 4, packet->presses[stair]);
    }
    frame[53] = stair_audio_crc8(frame, 53);
    return true;
}

// Reject unknown, truncated, or corrupt datagrams without changing the output
static inline bool stair_audio_decode(const uint8_t *frame, size_t length,
                                     stair_audio_packet_t *packet_out)
{
    if (frame == NULL || packet_out == NULL || length != STAIR_AUDIO_FRAME_SIZE ||
        frame[0] != 0x53 || frame[1] != 0x41 ||
        frame[2] != STAIR_AUDIO_PROTOCOL_VERSION || frame[3] != 1 ||
        frame[53] != stair_audio_crc8(frame, 53))
    {
        return false;
    }
    stair_audio_packet_t packet = {0};
    packet.session = stair_audio_read_u32(frame + 4);
    packet.sequence = stair_audio_read_u32(frame + 8);
    packet.pressed_mask = frame[12];
    memcpy(packet.velocity, frame + 13, STAIR_AUDIO_STAIR_COUNT);
    for (unsigned stair = 0; stair < STAIR_AUDIO_STAIR_COUNT; ++stair)
    {
        packet.presses[stair] = stair_audio_read_u32(frame + 21 + stair * 4);
    }
    if (!stair_audio_packet_valid(&packet))
    {
        return false;
    }
    *packet_out = packet;
    return true;
}
