
#include <Adafruit_NeoPixel.h>

#define LED_PIN 18
#define INPUT_PIN 34
#define NUM_LEDS 300
#define NUM_STAIRS 8

#define LIGHT_TIME 500

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

unsigned long lastSignalTime = 0;
int lastStair = -1;

void setup() {
  Serial.begin(115200);

  strip.begin();
  strip.setBrightness(30);
  strip.show();
}

void loop() {
  int value = analogRead(INPUT_PIN);

  int stair = -1;

  // Convert analog reading into stair number
  if (value > 0 && value <= 4095) {
    stair = map(value, 0, 4095, 1, 8);
  }

  if (stair != -1 && value > 0) {
    lastStair = stair;
    lastSignalTime = millis();

    Serial.println(stair);
  }

  strip.clear();

  if (lastStair != -1 && millis() - lastSignalTime < LIGHT_TIME) {
    int startLED = (lastStair - 1) * 300 / 8;
    int endLED = lastStair * 300 / 8;

    for (int i = startLED; i < endLED; i++) {
      strip.setPixelColor(i, strip.Color(255, 0, 0));
    }
  }

  strip.show();
}
