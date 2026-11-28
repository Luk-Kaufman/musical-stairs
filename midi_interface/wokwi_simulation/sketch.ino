// Reference: this project's Wokwi simulation
// https://wokwi.com/projects/477899126044973057

// Project Headers
#include "esp_timer.h"
#include "stair_player.h"

// Dillon Tryhorn 2026

// Casio MIDI tone values, not the keyboard's displayed tone number
// Reference: CT-S190 tone list, Bank Select MSB and Program Change values
// https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf
static constexpr int CASIO_BANK_MSB = 0;
static constexpr int CASIO_PROGRAM = 0;
static_assert(CASIO_BANK_MSB >= 0 && CASIO_BANK_MSB <= 127, "Bank MSB must be 0-127");
static_assert(CASIO_PROGRAM >= 0 && CASIO_PROGRAM <= 127, "Program must be 0-127");

// Buttons stand in for footstep messages from the other ESP32 boards
static const uint8_t button_pins[] = {4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t led_pins[] = {35, 36, 37, 38, 39, 40, 41, 42};
static_assert(sizeof(button_pins) == STAIR_COUNT, "Provide one button per stair"); //when adding more stairs
static stair_player_t player;

// Serial output stands in for the keyboard's USB MIDI connection
static bool send_midi(uint8_t status, uint8_t note, uint8_t velocity)
{
    // Show Program Change with its single data byte and zero USB MIDI padding
    if ((status & 0xF0) == 0xC0)
    {
        Serial.printf("[%lld ms] PROGRAM  ch=%u program=%u | USB-MIDI %02X %02X %02X 00\n",
                      (long long)(esp_timer_get_time() / 1000),
                      (status & 0x0F) + 1, note, status >> 4, status, note);
        return true;
    }
    const char *event = (status & 0xF0) == 0x90 ? "NOTE ON " :
                        (status & 0xF0) == 0x80 ? "NOTE OFF" : "CONTROL ";
    Serial.printf("[%lld ms] %s ch=%u note=%u velocity=%3u | USB-MIDI %02X %02X %02X %02X\n",
                  (long long)(esp_timer_get_time() / 1000), event,
                  (status & 0x0F) + 1, note, velocity, status >> 4, status, note, velocity);
    return true;
}

void setup()
{
    Serial.begin(115200);
    Serial.println("Musical stairs: Wokwi simulation");
    Serial.printf("Each button press triggers one %d ms note.\n", NOTE_DURATION_MS);
    Serial.println("This simulator cannot generate audio or use ESP-NOW, so it is mainly used for validating USB MIDI messages.");
    send_midi(0xB0 | MIDI_CHANNEL, 120, 0); // All sound off
    send_midi(0xB0 | MIDI_CHANNEL, 0, CASIO_BANK_MSB); // Bank Select MSB
    send_midi(0xC0 | MIDI_CHANNEL, CASIO_PROGRAM, 0); // Program Change

    for (size_t stair = 0; stair < STAIR_COUNT; stair++) {
        pinMode(button_pins[stair], INPUT_PULLUP);
        pinMode(led_pins[stair], OUTPUT);
        digitalWrite(led_pins[stair], LOW);
    }
}

void loop()
{
    int64_t now = esp_timer_get_time();
    stair_player_poll(&player, now, send_midi);

    for (size_t stair = 0; stair < STAIR_COUNT; stair++) 
	{
        bool pressed = digitalRead(button_pins[stair]) == LOW;
        stair_player_set_input(&player, (uint8_t)stair, pressed ? 100 : 0, now, send_midi);
        digitalWrite(led_pins[stair], player.note_until[stair] > now ? HIGH : LOW);
    }
    delay(1);
}
