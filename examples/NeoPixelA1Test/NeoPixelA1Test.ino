#include <Adafruit_NeoPixel.h>

// Standalone RGB LED module test for the integrated wiring.
// Wiring:
// LED DIN/S -> UNO A1
// LED VCC   -> 5V
// LED GND   -> GND
const byte LED_PIN = A1;
const byte LED_COUNT = 8;

Adafruit_NeoPixel pixels(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

void setup() {
  Serial.begin(9600);
  pixels.begin();
  pixels.clear();
  pixels.show();
  Serial.println(F("NeoPixel A1 test started."));
  Serial.println(F("Expected: all pixels cycle red, green, blue, white."));
}

void loop() {
  showAll(80, 0, 0, F("RED"));
  delay(800);
  showAll(0, 80, 0, F("GREEN"));
  delay(800);
  showAll(0, 0, 80, F("BLUE"));
  delay(800);
  showAll(60, 60, 60, F("WHITE"));
  delay(800);
  showAll(0, 0, 0, F("OFF"));
  delay(500);
}

void showAll(byte r, byte g, byte b, const __FlashStringHelper *name) {
  Serial.print(F("LED_A1="));
  Serial.println(name);
  for (byte i = 0; i < LED_COUNT; i++) {
    pixels.setPixelColor(i, pixels.Color(r, g, b));
  }
  pixels.show();
}
