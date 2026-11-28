#pragma once

// System Headers
#include <stdbool.h>
#include <stdint.h>

// Dillon Tryhorn 2026

typedef struct
{
    // Track the next setup message that has not yet been queued
    uint8_t next_message;
} midi_instrument_t;

// Queue the keyboard setup sequence in order while retrying a busy MIDI sender
// Bank Select MSB and zero-based program reference: CT-S190 Tone List, EN-39 onward
// https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf#page=40
static inline bool midi_instrument_poll(midi_instrument_t *instrument,
                                       uint8_t channel, uint8_t bank, uint8_t program,
                                       bool (*send)(uint8_t, uint8_t, uint8_t))
{
    // Reject a channel, bank, or program outside the MIDI message limits
    if (channel > 15 || bank > 127 || program > 127)
    {
        return false;
    }

    const uint8_t messages[][3] = {
        {(uint8_t)(0xB0 | channel), 120, 0}, // All Sound Off
        {(uint8_t)(0xB0 | channel), 0, bank}, // Bank Select MSB
        {(uint8_t)(0xC0 | channel), program, 0}, // Program Change + padding
    };
    const unsigned count = sizeof(messages) / sizeof(messages[0]);
    // Submit only the next pending message until every setup message is queued
    if (instrument->next_message < count)
    {
        const uint8_t *message = messages[instrument->next_message];
        // Advance only after the sender accepts the message for transmission
        if (send(message[0], message[1], message[2]))
        {
            ++instrument->next_message;
        }
    }
    return instrument->next_message == count;
}
