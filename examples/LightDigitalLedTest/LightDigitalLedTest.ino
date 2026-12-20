#include <Adafruit_NeoPixel.h>

// Temporary UNO wiring for this standalone module test:
// Light sensor DO/S -> A0  (A0 can be used as a digital input on UNO)
// Light sensor VCC  -> 5V
// Light sensor GND  -> GND
// WCMCU-2812B-8 DIN -> D10
// WCMCU-2812B-8 VCC -> 5V
// WCMCU-2812B-8 GND -> GND
//
// Standalone test wiring only. Integrated UNO-B wiring uses LED DIN -> D5 and
// light AO -> A2.
const byte LIGHT_DO_PIN = A0;
const byte LED_PIN = 10;
const byte LED_COUNT = 8;

// The current 3-pin light sensor has only DO, so it can only tell whether the
// onboard threshold is reached. It cannot measure continuous brightness.
const bool USE_ANALOG_LIGHT_SENSOR = false;

// Reserved for this standalone sketch only. Integrated UNO-B wiring keeps AO on
// A2 and uses D5 for the LED ring data pin.
const byte LIGHT_AO_PIN = A1;
const int ANALOG_BRIGHT_VALUE = 180;
const int ANALOG_DARK_VALUE = 850;
const byte DARKNESS_ON_LEVEL = 35;       // 0..255, lower = easier to turn on
const byte MIN_DARK_BRIGHTNESS = 24;     // 0..255
const byte MAX_DARK_BRIGHTNESS = 150;    // 0..255, keep moderate for USB power

// User-observed behavior: the old logic was reversed. For this module, DO=LOW
// is interpreted as bright / light detected, and DO=HIGH as dark.
const byte LIGHT_DO_ACTIVE_WHEN_BRIGHT = LOW;
const byte DIGITAL_DARK_BRIGHTNESS = 120;

const unsigned long PRINT_INTERVAL_MS = 300;
const unsigned long LED_UPDATE_INTERVAL_MS = 50;

Adafruit_NeoPixel pixels(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

struct LightReading {
  byte doState;
  int analogRaw;
  byte darkness;       // 0 = bright, 255 = dark
  byte ledCount;
  byte brightness;
  bool dark;
};

unsigned long lastPrintMs = 0;
unsigned long lastLedUpdateMs = 0;
LightReading lastReading = {LOW, -1, 0, 0, 0, false};

void setup() {
  pinMode(LIGHT_DO_PIN, INPUT);

  Serial.begin(9600);
  pixels.begin();
  pixels.clear();
  pixels.show();

  Serial.println(F("Light sensor + WCMCU-2812B-8 test started."));
  Serial.println(F("Wiring: light DO->A0, WCMCU-2812B-8 DIN->D10."));
  Serial.println(F("Current default is digital-only DO mode: dark=LED on, bright=LED off."));
  Serial.println(F("For real brightness levels, use a light sensor AO pin and enable USE_ANALOG_LIGHT_SENSOR."));
}

void loop() {
  LightReading reading = readLight();
  unsigned long now = millis();

  if (now - lastPrintMs >= PRINT_INTERVAL_MS) {
    lastPrintMs = now;
    printReading(reading);
  }

  if (now - lastLedUpdateMs >= LED_UPDATE_INTERVAL_MS) {
    lastLedUpdateMs = now;
    updateLed(reading);
    lastReading = reading;
  }
}

LightReading readLight() {
  LightReading reading;
  reading.doState = digitalRead(LIGHT_DO_PIN);
  reading.analogRaw = -1;

  if (USE_ANALOG_LIGHT_SENSOR) {
    reading.analogRaw = readFilteredAnalog(LIGHT_AO_PIN);
    reading.darkness = (byte)mapConstrained(reading.analogRaw, ANALOG_BRIGHT_VALUE, ANALOG_DARK_VALUE, 0, 255);
    reading.dark = (reading.darkness >= DARKNESS_ON_LEVEL);

    if (reading.dark) {
      reading.ledCount = (byte)mapConstrained(reading.darkness, DARKNESS_ON_LEVEL, 255, 1, LED_COUNT);
      reading.brightness = (byte)mapConstrained(reading.darkness, DARKNESS_ON_LEVEL, 255,
                                               MIN_DARK_BRIGHTNESS, MAX_DARK_BRIGHTNESS);
    } else {
      reading.ledCount = 0;
      reading.brightness = 0;
    }

    return reading;
  }

  bool bright = (reading.doState == LIGHT_DO_ACTIVE_WHEN_BRIGHT);
  reading.dark = !bright;
  reading.darkness = reading.dark ? 255 : 0;
  reading.ledCount = reading.dark ? LED_COUNT : 0;
  reading.brightness = reading.dark ? DIGITAL_DARK_BRIGHTNESS : 0;
  return reading;
}

int readFilteredAnalog(byte pin) {
  static int filtered = -1;
  int raw = analogRead(pin);

  if (filtered < 0) {
    filtered = raw;
  } else {
    filtered = (filtered * 7 + raw) / 8;
  }

  return filtered;
}

void printReading(const LightReading &reading) {
  Serial.print(F("DO="));
  Serial.print(reading.doState == HIGH ? F("HIGH") : F("LOW"));

  if (USE_ANALOG_LIGHT_SENSOR) {
    Serial.print(F("  AO="));
    Serial.print(reading.analogRaw);
    Serial.print(F("  darkness="));
    Serial.print(reading.darkness);
  } else {
    Serial.print(F("  interpreted="));
    Serial.print(reading.dark ? F("DARK") : F("BRIGHT"));
  }

  Serial.print(F("  leds="));
  Serial.print(reading.ledCount);
  Serial.print(F("/"));
  Serial.print(LED_COUNT);
  Serial.print(F("  brightness="));
  Serial.println(reading.brightness);
}

void updateLed(const LightReading &reading) {
  if (reading.ledCount == lastReading.ledCount &&
      reading.brightness == lastReading.brightness &&
      reading.dark == lastReading.dark) {
    return;
  }

  pixels.clear();

  for (byte i = 0; i < reading.ledCount; i++) {
    byte red = reading.brightness;
    byte green = (byte)((uint16_t)reading.brightness * 65 / 100);
    byte blue = (byte)((uint16_t)reading.brightness * 16 / 100);
    pixels.setPixelColor(i, pixels.Color(red, green, blue));
  }

  pixels.show();
}

long mapConstrained(long value, long fromLow, long fromHigh, long toLow, long toHigh) {
  if (fromLow == fromHigh) {
    return toHigh;
  }

  long mapped = toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);

  if (toLow < toHigh) {
    if (mapped < toLow) return toLow;
    if (mapped > toHigh) return toHigh;
  } else {
    if (mapped > toLow) return toLow;
    if (mapped < toHigh) return toHigh;
  }

  return mapped;
}
