
#include <Adafruit_NeoPixel.h>

#define LED_PIN 18
#define NUM_LEDS 300

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

void setup() {
  strip.begin();
  strip.setBrightness(50);
  strip.show(); 
}

void loop() {
  // Red
  strip.fill(strip.Color(255, 0, 0));
  strip.show();
  delay(1000);

  // Green
  strip.fill(strip.Color(0, 255, 0));
  strip.show();
  delay(1000);

  // Blue
  strip.fill(strip.Color(0, 0, 255));
  strip.show();
  delay(1000);

  // Off
  strip.clear();
  strip.show();
  delay(1000);
}
