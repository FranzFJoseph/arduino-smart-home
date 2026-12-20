// UNO environment + light + garage integration.
//
// Hardware scope:
//   - SHT31 + fan + 7-pin SPI OLED
//   - 4-pin DO/AO light sensor + optional WCMCU-2812B-8 / NeoPixel ring
//   - IR receiver + remote controlled garage servo
//
// Front door access remains an independent system.

#include <Adafruit_NeoPixel.h>
#include <Wire.h>
#include <avr/pgmspace.h>
#include <string.h>

const byte IR_PIN = 2;

const byte OLED_SCK_PIN = 3;
const byte OLED_SDA_PIN = 4;
const byte LED_PIN = 5;
const byte FAN_PWM_PIN = 6;
const byte FAN_DIR_PIN = 7;
const byte OLED_RES_PIN = 8;
const byte OLED_DC_PIN = 9;
const byte OLED_CS_PIN = 10;
const byte GARAGE_SERVO_PIN = 11;
const byte SPARE_PIN = 12;
const byte STATUS_LED_PIN = 13;

const byte LIGHT_DO_PIN = A0;
const byte LIGHT_AO_PIN = A2;
const byte GARAGE_LIMIT_RESERVED_PIN = A3;
const byte SHT31_SDA_PIN = A4;
const byte SHT31_SCL_PIN = A5;
const byte SHT31_ADDR_PRIMARY = 0x44;
const byte SHT31_ADDR_SECONDARY = 0x45;

const byte LED_COUNT = 8;
const bool LED_RING_INSTALLED = true;
const bool IR_REMOTE_ACTIONS_ENABLED = true;
const uint8_t OLED_COLUMN_OFFSET = 2;

const byte FAN_OFF_PWM = 0;
const byte FAN_LOW_PWM = 110;
const byte FAN_MEDIUM_PWM = 175;
const byte FAN_HIGH_PWM = 255;

const float TEMP_LOW_ON = 24.0;
const float TEMP_MEDIUM_ON = 28.0;
const float TEMP_HIGH_ON = 32.0;

const byte LIGHT_DO_ACTIVE_WHEN_BRIGHT = LOW;
const bool LIGHT_AO_HIGH_MEANS_DARK = true;
const byte LED_GLOBAL_BRIGHTNESS = 50;  // Matches the Adafruit NeoPixel course examples.
const byte DIGITAL_DARK_BRIGHTNESS = 120;
const byte FORCE_LIGHT_BRIGHTNESS = 120;
const byte LED_TEST_BRIGHTNESS = 80;

const int DEFAULT_GARAGE_CLOSED_ANGLE = 90;
const int DEFAULT_GARAGE_OPEN_ANGLE = 0;
const unsigned long SENSOR_READ_INTERVAL_MS = 2000;
const unsigned long LED_UPDATE_INTERVAL_MS = 80;
const unsigned long REMOTE_ACTION_DEBOUNCE_MS = 260;
const byte ENV_REQUIRED_STABLE_READS = 2;
const int LIGHT_AO_DISPLAY_DELTA = 25;
const byte IR_BUTTON_COUNT = 17;
const byte SERIAL_BUFFER_SIZE = 64;
const unsigned long SERIAL_COMMAND_IDLE_FLUSH_MS = 160;

Adafruit_NeoPixel pixels(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

enum FanMode {
  FAN_MODE_AUTO,
  FAN_MODE_FORCE_OFF,
  FAN_MODE_FORCE_LOW,
  FAN_MODE_FORCE_MEDIUM,
  FAN_MODE_FORCE_HIGH
};

enum FanLevel {
  FAN_LEVEL_OFF,
  FAN_LEVEL_LOW,
  FAN_LEVEL_MEDIUM,
  FAN_LEVEL_HIGH
};

enum LightMode {
  LIGHT_MODE_AUTO,
  LIGHT_MODE_FORCE_ON,
  LIGHT_MODE_FORCE_OFF
};

enum GarageState {
  GARAGE_CLOSED,
  GARAGE_OPEN
};

enum SystemMode {
  SYSTEM_MODE_HOME,
  SYSTEM_MODE_SAFE
};

enum RemoteButton {
  BUTTON_NONE,
  BUTTON_0,
  BUTTON_1,
  BUTTON_2,
  BUTTON_3,
  BUTTON_4,
  BUTTON_5,
  BUTTON_6,
  BUTTON_7,
  BUTTON_8,
  BUTTON_9,
  BUTTON_STAR,
  BUTTON_HASH,
  BUTTON_UP,
  BUTTON_DOWN,
  BUTTON_LEFT,
  BUTTON_RIGHT,
  BUTTON_OK,
  BUTTON_UNKNOWN
};

struct LightReading {
  byte doState;
  bool dark;
  int analogRaw;
};

struct IrManualMapEntry {
  RemoteButton button;
  uint32_t code;
};

// Fill these values from the Serial Monitor line `IR_SCAN ... NORM24=0x......`.
// Checked with the physical remote; actions are enabled by IR_REMOTE_ACTIONS_ENABLED.
const IrManualMapEntry MANUAL_IR_MAP[IR_BUTTON_COUNT] = {
  {BUTTON_0, 0xFF19E6UL},
  {BUTTON_1, 0xFF45BAUL},
  {BUTTON_2, 0xFF46B9UL},
  {BUTTON_3, 0xFF47B8UL},
  {BUTTON_4, 0xFF44BBUL},
  {BUTTON_5, 0xFF40BFUL},
  {BUTTON_6, 0xFF43BCUL},
  {BUTTON_7, 0xFF07F8UL},
  {BUTTON_8, 0xFF15EAUL},
  {BUTTON_9, 0xFF09F6UL},
  {BUTTON_STAR, 0xFF16E9UL},
  {BUTTON_HASH, 0xFF0DF2UL},
  {BUTTON_UP, 0xFF18E7UL},
  {BUTTON_DOWN, 0xFF52ADUL},
  {BUTTON_LEFT, 0xFF08F7UL},
  {BUTTON_RIGHT, 0xFF5AA5UL},
  {BUTTON_OK, 0xFF1CE3UL}
};

FanMode fanMode = FAN_MODE_FORCE_OFF;
FanLevel currentFanLevel = FAN_LEVEL_OFF;
LightMode lightMode = LIGHT_MODE_AUTO;
GarageState garageState = GARAGE_CLOSED;
SystemMode systemMode = SYSTEM_MODE_HOME;

int garageClosedAngle = DEFAULT_GARAGE_CLOSED_ANGLE;
int garageOpenAngle = DEFAULT_GARAGE_OPEN_ANGLE;

LightReading lastLight = {LOW, false, 0};
float lastTemperatureC = 0.0;
float lastHumidity = 0.0;
bool envSensorOk = false;
byte consecutiveEnvOk = 0;
bool sht31Detected = false;
byte sht31Address = SHT31_ADDR_PRIMARY;
int sht31LastError = 0;
unsigned long lastSensorReadMs = 0;
unsigned long lastLedUpdateMs = 0;
unsigned long lastRemoteActionMs = 0;
RemoteButton lastRemoteButton = BUTTON_NONE;
uint32_t lastIrCode = 0;

char serialBuffer[SERIAL_BUFFER_SIZE];
byte serialBufferLength = 0;
unsigned long lastSerialByteMs = 0;

const uint8_t GLYPH_SPACE[5] PROGMEM = {0x00, 0x00, 0x00, 0x00, 0x00};
const uint8_t GLYPH_0[5] PROGMEM = {0x3E, 0x51, 0x49, 0x45, 0x3E};
const uint8_t GLYPH_1[5] PROGMEM = {0x00, 0x42, 0x7F, 0x40, 0x00};
const uint8_t GLYPH_2[5] PROGMEM = {0x42, 0x61, 0x51, 0x49, 0x46};
const uint8_t GLYPH_3[5] PROGMEM = {0x21, 0x41, 0x45, 0x4B, 0x31};
const uint8_t GLYPH_4[5] PROGMEM = {0x18, 0x14, 0x12, 0x7F, 0x10};
const uint8_t GLYPH_5[5] PROGMEM = {0x27, 0x45, 0x45, 0x45, 0x39};
const uint8_t GLYPH_6[5] PROGMEM = {0x3C, 0x4A, 0x49, 0x49, 0x30};
const uint8_t GLYPH_7[5] PROGMEM = {0x01, 0x71, 0x09, 0x05, 0x03};
const uint8_t GLYPH_8[5] PROGMEM = {0x36, 0x49, 0x49, 0x49, 0x36};
const uint8_t GLYPH_9[5] PROGMEM = {0x06, 0x49, 0x49, 0x29, 0x1E};
const uint8_t GLYPH_A[5] PROGMEM = {0x7E, 0x11, 0x11, 0x11, 0x7E};
const uint8_t GLYPH_C[5] PROGMEM = {0x3E, 0x41, 0x41, 0x41, 0x22};
const uint8_t GLYPH_D[5] PROGMEM = {0x7F, 0x41, 0x41, 0x22, 0x1C};
const uint8_t GLYPH_E[5] PROGMEM = {0x7F, 0x49, 0x49, 0x49, 0x41};
const uint8_t GLYPH_F[5] PROGMEM = {0x7F, 0x09, 0x09, 0x09, 0x01};
const uint8_t GLYPH_G[5] PROGMEM = {0x3E, 0x41, 0x49, 0x49, 0x7A};
const uint8_t GLYPH_H[5] PROGMEM = {0x7F, 0x08, 0x08, 0x08, 0x7F};
const uint8_t GLYPH_I[5] PROGMEM = {0x00, 0x41, 0x7F, 0x41, 0x00};
const uint8_t GLYPH_L[5] PROGMEM = {0x7F, 0x40, 0x40, 0x40, 0x40};
const uint8_t GLYPH_M[5] PROGMEM = {0x7F, 0x02, 0x0C, 0x02, 0x7F};
const uint8_t GLYPH_N[5] PROGMEM = {0x7F, 0x04, 0x08, 0x10, 0x7F};
const uint8_t GLYPH_O[5] PROGMEM = {0x3E, 0x41, 0x41, 0x41, 0x3E};
const uint8_t GLYPH_P[5] PROGMEM = {0x7F, 0x09, 0x09, 0x09, 0x06};
const uint8_t GLYPH_R[5] PROGMEM = {0x7F, 0x09, 0x19, 0x29, 0x46};
const uint8_t GLYPH_S[5] PROGMEM = {0x46, 0x49, 0x49, 0x49, 0x31};
const uint8_t GLYPH_T[5] PROGMEM = {0x01, 0x01, 0x7F, 0x01, 0x01};
const uint8_t GLYPH_U[5] PROGMEM = {0x3F, 0x40, 0x40, 0x40, 0x3F};
const uint8_t GLYPH_W[5] PROGMEM = {0x3F, 0x40, 0x38, 0x40, 0x3F};
const uint8_t GLYPH_COLON[5] PROGMEM = {0x00, 0x36, 0x36, 0x00, 0x00};
const uint8_t GLYPH_DOT[5] PROGMEM = {0x00, 0x60, 0x60, 0x00, 0x00};
const uint8_t GLYPH_MINUS[5] PROGMEM = {0x08, 0x08, 0x08, 0x08, 0x08};
const uint8_t GLYPH_PERCENT[5] PROGMEM = {0x23, 0x13, 0x08, 0x64, 0x62};

const uint8_t* glyphForChar(char c) {
  if (c >= 'a' && c <= 'z') {
    c = c - 'a' + 'A';
  }

  switch (c) {
    case '0': return GLYPH_0;
    case '1': return GLYPH_1;
    case '2': return GLYPH_2;
    case '3': return GLYPH_3;
    case '4': return GLYPH_4;
    case '5': return GLYPH_5;
    case '6': return GLYPH_6;
    case '7': return GLYPH_7;
    case '8': return GLYPH_8;
    case '9': return GLYPH_9;
    case 'A': return GLYPH_A;
    case 'C': return GLYPH_C;
    case 'D': return GLYPH_D;
    case 'E': return GLYPH_E;
    case 'F': return GLYPH_F;
    case 'G': return GLYPH_G;
    case 'H': return GLYPH_H;
    case 'I': return GLYPH_I;
    case 'L': return GLYPH_L;
    case 'M': return GLYPH_M;
    case 'N': return GLYPH_N;
    case 'O': return GLYPH_O;
    case 'P': return GLYPH_P;
    case 'R': return GLYPH_R;
    case 'S': return GLYPH_S;
    case 'T': return GLYPH_T;
    case 'U': return GLYPH_U;
    case 'W': return GLYPH_W;
    case ':': return GLYPH_COLON;
    case '.': return GLYPH_DOT;
    case '-': return GLYPH_MINUS;
    case '%': return GLYPH_PERCENT;
    case ' ':
    default:
      return GLYPH_SPACE;
  }
}

const char* fanLevelName(FanLevel level) {
  switch (level) {
    case FAN_LEVEL_LOW: return "LOW";
    case FAN_LEVEL_MEDIUM: return "MED";
    case FAN_LEVEL_HIGH: return "HIGH";
    case FAN_LEVEL_OFF:
    default: return "OFF";
  }
}

const char* fanModeName(FanMode mode) {
  switch (mode) {
    case FAN_MODE_AUTO: return "AUTO";
    case FAN_MODE_FORCE_OFF: return "OFF";
    case FAN_MODE_FORCE_LOW: return "LOW";
    case FAN_MODE_FORCE_MEDIUM: return "MED";
    case FAN_MODE_FORCE_HIGH: return "HIGH";
    default: return "?";
  }
}

const char* lightModeName(LightMode mode) {
  switch (mode) {
    case LIGHT_MODE_AUTO: return "AUTO";
    case LIGHT_MODE_FORCE_ON: return "ON";
    case LIGHT_MODE_FORCE_OFF: return "OFF";
    default: return "?";
  }
}

const char* systemModeName(SystemMode mode) {
  switch (mode) {
    case SYSTEM_MODE_HOME: return "HOME";
    case SYSTEM_MODE_SAFE: return "SAFE";
    default: return "?";
  }
}

FanLevel levelForTemperature(float temperatureC) {
  if (temperatureC >= TEMP_HIGH_ON) {
    return FAN_LEVEL_HIGH;
  }
  if (temperatureC >= TEMP_MEDIUM_ON) {
    return FAN_LEVEL_MEDIUM;
  }
  if (temperatureC >= TEMP_LOW_ON) {
    return FAN_LEVEL_LOW;
  }
  return FAN_LEVEL_OFF;
}

bool i2cDevicePresent(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

uint8_t sht31Crc(const uint8_t* data, byte length) {
  uint8_t crc = 0xFF;
  for (byte i = 0; i < length; i++) {
    crc ^= data[i];
    for (byte bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}

bool detectSht31() {
  if (i2cDevicePresent(SHT31_ADDR_PRIMARY)) {
    sht31Address = SHT31_ADDR_PRIMARY;
    sht31Detected = true;
    sht31LastError = 0;
    return true;
  }

  if (i2cDevicePresent(SHT31_ADDR_SECONDARY)) {
    sht31Address = SHT31_ADDR_SECONDARY;
    sht31Detected = true;
    sht31LastError = 0;
    return true;
  }

  sht31Detected = false;
  sht31LastError = 100;
  return false;
}

bool readSht31(float &temperatureC, float &humidity) {
  if (!sht31Detected && !detectSht31()) {
    return false;
  }

  Wire.beginTransmission(sht31Address);
  Wire.write(0x24);  // Single shot, high repeatability, clock stretching disabled.
  Wire.write(0x00);
  byte error = Wire.endTransmission();
  if (error != 0) {
    sht31LastError = error;
    sht31Detected = false;
    return false;
  }

  delay(16);

  byte count = Wire.requestFrom((uint8_t)sht31Address, (uint8_t)6);
  if (count != 6) {
    sht31LastError = 20 + count;
    while (Wire.available() > 0) {
      Wire.read();
    }
    return false;
  }

  uint8_t buffer[6];
  for (byte i = 0; i < 6; i++) {
    buffer[i] = (uint8_t)Wire.read();
  }

  if (sht31Crc(buffer, 2) != buffer[2] || sht31Crc(buffer + 3, 2) != buffer[5]) {
    sht31LastError = 30;
    return false;
  }

  uint16_t rawTemperature = ((uint16_t)buffer[0] << 8) | buffer[1];
  uint16_t rawHumidity = ((uint16_t)buffer[3] << 8) | buffer[4];

  temperatureC = -45.0 + 175.0 * ((float)rawTemperature / 65535.0);
  humidity = 100.0 * ((float)rawHumidity / 65535.0);

  if (humidity < 0.0 || humidity > 100.0 || temperatureC < -40.0 || temperatureC > 125.0) {
    sht31LastError = 40;
    return false;
  }

  sht31LastError = 0;
  return true;
}

bool envReadyForAuto() {
  return envSensorOk && consecutiveEnvOk >= ENV_REQUIRED_STABLE_READS;
}

FanLevel levelForMode(FanMode mode, float temperatureC, bool autoSensorReady) {
  switch (mode) {
    case FAN_MODE_FORCE_OFF: return FAN_LEVEL_OFF;
    case FAN_MODE_FORCE_LOW: return FAN_LEVEL_LOW;
    case FAN_MODE_FORCE_MEDIUM: return FAN_LEVEL_MEDIUM;
    case FAN_MODE_FORCE_HIGH: return FAN_LEVEL_HIGH;
    case FAN_MODE_AUTO:
    default:
      return autoSensorReady ? levelForTemperature(temperatureC) : FAN_LEVEL_OFF;
  }
}

byte pwmForLevel(FanLevel level) {
  switch (level) {
    case FAN_LEVEL_LOW: return FAN_LOW_PWM;
    case FAN_LEVEL_MEDIUM: return FAN_MEDIUM_PWM;
    case FAN_LEVEL_HIGH: return FAN_HIGH_PWM;
    case FAN_LEVEL_OFF:
    default: return FAN_OFF_PWM;
  }
}

void spiSendByte(uint8_t value) {
  for (uint8_t i = 0; i < 8; i++) {
    digitalWrite(OLED_SCK_PIN, LOW);
    digitalWrite(OLED_SDA_PIN, (value & 0x80) ? HIGH : LOW);
    value <<= 1;
    digitalWrite(OLED_SCK_PIN, HIGH);
  }
}

void oledCommand(uint8_t command) {
  digitalWrite(OLED_DC_PIN, LOW);
  digitalWrite(OLED_CS_PIN, LOW);
  spiSendByte(command);
  digitalWrite(OLED_CS_PIN, HIGH);
}

void oledData(uint8_t data) {
  digitalWrite(OLED_DC_PIN, HIGH);
  digitalWrite(OLED_CS_PIN, LOW);
  spiSendByte(data);
  digitalWrite(OLED_CS_PIN, HIGH);
}

void oledSetPosition(uint8_t page, uint8_t column) {
  column += OLED_COLUMN_OFFSET;
  oledCommand(0xB0 + page);
  oledCommand(0x10 | (column >> 4));
  oledCommand(0x00 | (column & 0x0F));
}

void oledClearLine(uint8_t page) {
  oledSetPosition(page, 0);
  for (uint8_t column = 0; column < 128; column++) {
    oledData(0x00);
  }
}

void oledClear() {
  for (uint8_t page = 0; page < 8; page++) {
    oledClearLine(page);
  }
}

void oledWriteMirroredChar(char c) {
  const uint8_t* glyph = glyphForChar(c);
  oledData(0x00);
  for (int8_t i = 4; i >= 0; i--) {
    oledData(pgm_read_byte(glyph + i));
  }
}

void oledPrintAt(uint8_t page, uint8_t column, const char* text) {
  size_t textLength = strlen(text);
  size_t maxChars = (128 - column) / 6;
  if (textLength > maxChars) {
    textLength = maxChars;
  }

  oledClearLine(page);
  oledSetPosition(page, 128 - column - (textLength * 6));
  for (int8_t i = textLength - 1; i >= 0; i--) {
    oledWriteMirroredChar(text[i]);
  }
}

void oledInit() {
  const uint8_t initCommands[] = {
    0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
    0x8D, 0x14, 0x20, 0x02, 0xA0, 0xC8, 0xDA, 0x12,
    0x81, 0x66, 0xD9, 0xF1, 0xDB, 0x30, 0xA4, 0xA6, 0xAF
  };

  pinMode(OLED_SCK_PIN, OUTPUT);
  pinMode(OLED_SDA_PIN, OUTPUT);
  pinMode(OLED_RES_PIN, OUTPUT);
  pinMode(OLED_DC_PIN, OUTPUT);
  pinMode(OLED_CS_PIN, OUTPUT);

  digitalWrite(OLED_SCK_PIN, LOW);
  digitalWrite(OLED_SDA_PIN, LOW);
  digitalWrite(OLED_DC_PIN, LOW);
  digitalWrite(OLED_CS_PIN, HIGH);

  digitalWrite(OLED_RES_PIN, LOW);
  delay(10);
  digitalWrite(OLED_RES_PIN, HIGH);
  delay(10);

  for (uint8_t i = 0; i < sizeof(initCommands); i++) {
    oledCommand(initCommands[i]);
  }
  oledClear();
}

void setFanLevel(FanLevel level) {
  byte pwm = pwmForLevel(level);

  if (pwm == 0) {
    digitalWrite(FAN_DIR_PIN, LOW);
    digitalWrite(FAN_PWM_PIN, LOW);
  } else {
    digitalWrite(FAN_DIR_PIN, LOW);
    analogWrite(FAN_PWM_PIN, pwm);
  }

  currentFanLevel = level;
}

LightReading readLight() {
  LightReading reading;
  reading.doState = digitalRead(LIGHT_DO_PIN);
  reading.analogRaw = analogRead(LIGHT_AO_PIN);
  bool bright = (reading.doState == LIGHT_DO_ACTIVE_WHEN_BRIGHT);
  reading.dark = !bright;
  return reading;
}

bool ledShouldBeOn(const LightReading &reading) {
  switch (lightMode) {
    case LIGHT_MODE_FORCE_ON: return true;
    case LIGHT_MODE_FORCE_OFF: return false;
    case LIGHT_MODE_AUTO:
    default: return reading.dark;
  }
}

byte brightnessForAmbientLight(const LightReading &reading) {
  int darknessRaw = LIGHT_AO_HIGH_MEANS_DARK ? reading.analogRaw : (1023 - reading.analogRaw);
  darknessRaw = constrain(darknessRaw, 0, 1023);
  long brightness = map(darknessRaw, 0, 1023, DIGITAL_DARK_BRIGHTNESS / 2, DIGITAL_DARK_BRIGHTNESS);
  return (byte)constrain(brightness, DIGITAL_DARK_BRIGHTNESS / 2, DIGITAL_DARK_BRIGHTNESS);
}

void updateLedRing(const LightReading &reading) {
  if (!LED_RING_INSTALLED) {
    return;
  }

  bool ledOn = ledShouldBeOn(reading);
  pixels.clear();

  if (ledOn) {
    byte ambientBrightness = brightnessForAmbientLight(reading);
    byte red = ambientBrightness;
    byte green = (byte)(ambientBrightness * 65 / 100);
    byte blue = (byte)(ambientBrightness * 16 / 100);

    if (lightMode == LIGHT_MODE_FORCE_ON) {
      red = FORCE_LIGHT_BRIGHTNESS;
      green = FORCE_LIGHT_BRIGHTNESS;
      blue = FORCE_LIGHT_BRIGHTNESS;
    }

    for (byte i = 0; i < LED_COUNT; i++) {
      pixels.setPixelColor(i, pixels.Color(red, green, blue));
    }
  }

  pixels.show();
}

void showLedColor(byte red, byte green, byte blue) {
  if (!LED_RING_INSTALLED) {
    return;
  }

  for (byte i = 0; i < LED_COUNT; i++) {
    pixels.setPixelColor(i, pixels.Color(red, green, blue));
  }
  pixels.show();
}

void runLedSelfTest() {
  if (!LED_RING_INSTALLED) {
    Serial.println(F("LED_RING_DISABLED config=0"));
    return;
  }

  showLedColor(LED_TEST_BRIGHTNESS, 0, 0);
  delay(180);
  showLedColor(0, LED_TEST_BRIGHTNESS, 0);
  delay(180);
  showLedColor(0, 0, LED_TEST_BRIGHTNESS);
  delay(180);
  pixels.clear();
  pixels.show();
}

int clampServoAngle(int angle) {
  if (angle < 0) return 0;
  if (angle > 180) return 180;
  return angle;
}

void sendServoPulse(byte pin, int angle) {
  int safeAngle = clampServoAngle(angle);
  int pulseWidth = safeAngle * 11 + 500;
  digitalWrite(pin, HIGH);
  delayMicroseconds(pulseWidth);
  digitalWrite(pin, LOW);
  delayMicroseconds(20000 - pulseWidth);
}

void sendServoPulses(byte pin, int angle, unsigned int count) {
  for (unsigned int i = 0; i < count; i++) {
    sendServoPulse(pin, angle);
  }
}

void moveGarageTo(int angle, const char* reason) {
  int safeAngle = clampServoAngle(angle);
  Serial.print(F("GARAGE_SERVO angle="));
  Serial.print(safeAngle);
  Serial.print(F(" reason="));
  Serial.println(reason);
  sendServoPulses(GARAGE_SERVO_PIN, safeAngle, 45);
}

void openGarage() {
  moveGarageTo(garageOpenAngle, "open");
  garageState = GARAGE_OPEN;
}

void closeGarage() {
  moveGarageTo(garageClosedAngle, "close");
  garageState = GARAGE_CLOSED;
}

unsigned long measureCurrentPulse(byte state, unsigned long timeoutUs) {
  unsigned long start = micros();
  while (digitalRead(IR_PIN) == state) {
    if (micros() - start > timeoutUs) {
      return 0;
    }
  }
  return micros() - start;
}

bool readNecCode(uint32_t &codeOut, bool &repeatOut) {
  repeatOut = false;
  if (digitalRead(IR_PIN) != LOW) {
    return false;
  }

  unsigned long leaderLow = measureCurrentPulse(LOW, 12000);
  if (leaderLow < 8000 || leaderLow > 10500) {
    return false;
  }

  if (digitalRead(IR_PIN) != HIGH) {
    return false;
  }

  unsigned long leaderHigh = measureCurrentPulse(HIGH, 6000);
  if (leaderHigh >= 1800 && leaderHigh <= 3000) {
    if (lastIrCode != 0) {
      codeOut = lastIrCode;
      repeatOut = true;
      return true;
    }
    return false;
  }

  if (leaderHigh < 3800 || leaderHigh > 5200) {
    return false;
  }

  uint32_t value = 0;
  for (byte i = 0; i < 32; i++) {
    unsigned long bitLow = measureCurrentPulse(LOW, 1200);
    if (bitLow < 300 || bitLow > 900) {
      return false;
    }

    unsigned long bitHigh = measureCurrentPulse(HIGH, 2600);
    if (bitHigh < 300 || bitHigh > 2200) {
      return false;
    }

    if (bitHigh > 1000) {
      value |= (1UL << i);
    }
  }

  lastIrCode = value;
  codeOut = value;
  return true;
}

uint32_t necToCommonOrder(uint32_t rawCode) {
  return ((rawCode & 0x000000FFUL) << 24) |
         ((rawCode & 0x0000FF00UL) << 8) |
         ((rawCode & 0x00FF0000UL) >> 8) |
         ((rawCode & 0xFF000000UL) >> 24);
}

uint32_t normalizedNecCode(uint32_t rawCode) {
  return necToCommonOrder(rawCode) & 0x00FFFFFFUL;
}

const char* buttonName(RemoteButton button) {
  switch (button) {
    case BUTTON_0: return "0";
    case BUTTON_1: return "1";
    case BUTTON_2: return "2";
    case BUTTON_3: return "3";
    case BUTTON_4: return "4";
    case BUTTON_5: return "5";
    case BUTTON_6: return "6";
    case BUTTON_7: return "7";
    case BUTTON_8: return "8";
    case BUTTON_9: return "9";
    case BUTTON_STAR: return "*";
    case BUTTON_HASH: return "#";
    case BUTTON_UP: return "UP";
    case BUTTON_DOWN: return "DOWN";
    case BUTTON_LEFT: return "LEFT";
    case BUTTON_RIGHT: return "RIGHT";
    case BUTTON_OK: return "OK";
    case BUTTON_UNKNOWN: return "UNKNOWN";
    case BUTTON_NONE:
    default: return "NONE";
  }
}

byte indexForButton(RemoteButton button) {
  switch (button) {
    case BUTTON_0: return 0;
    case BUTTON_1: return 1;
    case BUTTON_2: return 2;
    case BUTTON_3: return 3;
    case BUTTON_4: return 4;
    case BUTTON_5: return 5;
    case BUTTON_6: return 6;
    case BUTTON_7: return 7;
    case BUTTON_8: return 8;
    case BUTTON_9: return 9;
    case BUTTON_STAR: return 10;
    case BUTTON_HASH: return 11;
    case BUTTON_UP: return 12;
    case BUTTON_DOWN: return 13;
    case BUTTON_LEFT: return 14;
    case BUTTON_RIGHT: return 15;
    case BUTTON_OK: return 16;
    case BUTTON_NONE:
    case BUTTON_UNKNOWN:
    default: return 255;
  }
}

RemoteButton buttonForIndex(byte index) {
  switch (index) {
    case 0: return BUTTON_0;
    case 1: return BUTTON_1;
    case 2: return BUTTON_2;
    case 3: return BUTTON_3;
    case 4: return BUTTON_4;
    case 5: return BUTTON_5;
    case 6: return BUTTON_6;
    case 7: return BUTTON_7;
    case 8: return BUTTON_8;
    case 9: return BUTTON_9;
    case 10: return BUTTON_STAR;
    case 11: return BUTTON_HASH;
    case 12: return BUTTON_UP;
    case 13: return BUTTON_DOWN;
    case 14: return BUTTON_LEFT;
    case 15: return BUTTON_RIGHT;
    case 16: return BUTTON_OK;
    default: return BUTTON_UNKNOWN;
  }
}

bool usefulIrCode(uint32_t code) {
  return code != 0 && code != 0x00FFFFFFUL;
}

RemoteButton buttonForManualIrCode(uint32_t code) {
  if (!usefulIrCode(code)) {
    return BUTTON_UNKNOWN;
  }

  for (byte i = 0; i < IR_BUTTON_COUNT; i++) {
    if (MANUAL_IR_MAP[i].code == code) {
      return MANUAL_IR_MAP[i].button;
    }
  }
  return BUTTON_UNKNOWN;
}

RemoteButton buttonForIrCode(uint32_t rawCode) {
  uint32_t commonCode = necToCommonOrder(rawCode);
  uint32_t normalizedCode = commonCode & 0x00FFFFFFUL;
  uint32_t low24Code = rawCode & 0x00FFFFFFUL;

  RemoteButton button = buttonForManualIrCode(normalizedCode);
  if (button != BUTTON_UNKNOWN) {
    return button;
  }

  button = buttonForManualIrCode(low24Code);
  if (button != BUTTON_UNKNOWN) {
    return button;
  }

  button = buttonForManualIrCode(commonCode);
  if (button != BUTTON_UNKNOWN) {
    return button;
  }

  return buttonForManualIrCode(rawCode);
}

bool manualIrMapHasAnyCode() {
  for (byte i = 0; i < IR_BUTTON_COUNT; i++) {
    if (usefulIrCode(MANUAL_IR_MAP[i].code)) {
      return true;
    }
  }
  return false;
}

void printHexFixed(uint32_t value, byte digits) {
  Serial.print(F("0x"));
  for (int8_t shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    byte nibble = (value >> shift) & 0x0F;
    Serial.print((char)(nibble < 10 ? ('0' + nibble) : ('A' + nibble - 10)));
  }
}

void printIrMap() {
  Serial.println(F(""));
  Serial.println(F("IR_MANUAL_MAP"));
  Serial.println(IR_REMOTE_ACTIONS_ENABLED ? F("actions=ENABLED") : F("actions=SCAN_ONLY"));
  for (byte i = 0; i < IR_BUTTON_COUNT; i++) {
    Serial.print(buttonName(MANUAL_IR_MAP[i].button));
    Serial.print(F("="));
    if (usefulIrCode(MANUAL_IR_MAP[i].code)) {
      printHexFixed(MANUAL_IR_MAP[i].code, MANUAL_IR_MAP[i].code > 0x00FFFFFFUL ? 8 : 6);
      Serial.println(F(""));
    } else {
      Serial.println(F("UNSET"));
    }
  }
  Serial.println(F(""));
}

void printIrScanHelp() {
  Serial.println(F("IR_SCAN_MODE: open Serial Monitor at 9600 baud and press one remote key at a time."));
  Serial.println(F("Record the NORM24 value for each key, then fill MANUAL_IR_MAP in this sketch."));
  Serial.println(IR_REMOTE_ACTIONS_ENABLED ? F("Remote actions are currently enabled.") : F("Remote actions are currently disabled."));
}

void printLightSensor() {
  LightReading reading = readLight();
  Serial.print(F("LIGHT_SENSOR do="));
  Serial.print(reading.doState == HIGH ? F("HIGH") : F("LOW"));
  Serial.print(F(" ao="));
  Serial.print(reading.analogRaw);
  Serial.print(F(" dark="));
  Serial.print(reading.dark ? F("1") : F("0"));
  Serial.print(F(" led_logic="));
  Serial.println(ledShouldBeOn(reading) ? F("ON") : F("OFF"));
}

const char* remoteActionName(RemoteButton button) {
  switch (button) {
    case BUTTON_OK: return "STATUS";
    case BUTTON_UP: return "GARAGE_OPEN";
    case BUTTON_DOWN: return "GARAGE_CLOSE";
    case BUTTON_LEFT: return "LIGHT_OFF";
    case BUTTON_RIGHT: return "LIGHT_ON";
    case BUTTON_0: return "STATUS";
    case BUTTON_1: return "LIGHT_AUTO";
    case BUTTON_2: return "LIGHT_ON";
    case BUTTON_3: return "LIGHT_OFF";
    case BUTTON_4: return "FAN_AUTO";
    case BUTTON_5: return "FAN_OFF";
    case BUTTON_6: return "FAN_LOW";
    case BUTTON_7: return "FAN_MED";
    case BUTTON_8: return "FAN_HIGH";
    case BUTTON_9: return "SCENE_RESET";
    case BUTTON_STAR: return "MODE_HOME";
    case BUTTON_HASH: return "MODE_SAFE";
    case BUTTON_UNKNOWN: return "UNKNOWN";
    case BUTTON_NONE:
    default: return "NONE";
  }
}

void runSht31Test() {
  float temperatureC = 0.0;
  float humidity = 0.0;
  bool ok = readSht31(temperatureC, humidity);

  Serial.print(F("SHT31_TEST addr="));
  printHexFixed(sht31Address, 2);
  Serial.print(F(" ok="));
  Serial.print(ok ? F("1") : F("0"));
  Serial.print(F(" err="));
  Serial.print(sht31LastError);

  if (ok) {
    lastTemperatureC = temperatureC;
    lastHumidity = humidity;
    envSensorOk = true;
    if (consecutiveEnvOk < 255) {
      consecutiveEnvOk++;
    }
    Serial.print(F(" temp_c="));
    Serial.print(lastTemperatureC, 1);
    Serial.print(F(" humidity="));
    Serial.print(lastHumidity, 1);
    applyFanControl();
    updateDisplay();
  }

  Serial.println(F(""));
}

void printStatus() {
  Serial.println(F(""));
  Serial.println(F("ENV_LIGHT_GARAGE_STATUS"));
  Serial.print(F("system_mode="));
  Serial.print(systemModeName(systemMode));
  Serial.print(F(" voice="));
  Serial.println(systemMode == SYSTEM_MODE_HOME ? F("ENABLED") : F("DISABLED"));

  Serial.print(F("sht31="));
  if (envReadyForAuto()) {
    Serial.print(F("STABLE"));
  } else if (envSensorOk) {
    Serial.print(F("UNSTABLE"));
  } else if (sht31Detected) {
    Serial.print(F("DETECTED"));
  } else {
    Serial.print(F("ERROR"));
  }
  Serial.print(F(" addr="));
  printHexFixed(sht31Address, 2);
  Serial.print(F(" err="));
  Serial.print(sht31LastError);
  Serial.print(F(" temp_c="));
  Serial.print(lastTemperatureC, 1);
  Serial.print(F(" humidity="));
  Serial.println(lastHumidity, 1);

  Serial.print(F("fan_mode="));
  Serial.print(fanModeName(fanMode));
  Serial.print(F(" fan_level="));
  Serial.print(fanLevelName(currentFanLevel));
  Serial.print(F(" pwm="));
  Serial.println(pwmForLevel(currentFanLevel));

  Serial.print(F("light_mode="));
  Serial.print(lightModeName(lightMode));
  Serial.print(F(" light_do="));
  Serial.print(lastLight.doState == HIGH ? F("HIGH") : F("LOW"));
  Serial.print(F(" light_ao="));
  Serial.print(lastLight.analogRaw);
  Serial.print(F(" light="));
  Serial.print(lastLight.dark ? F("DARK") : F("BRIGHT"));
  Serial.print(F(" led_logic="));
  Serial.print(ledShouldBeOn(lastLight) ? F("ON") : F("OFF"));
  Serial.print(F(" led_output="));
  Serial.println(LED_RING_INSTALLED ? F("ENABLED") : F("SKIPPED"));

  Serial.print(F("garage="));
  Serial.println(garageState == GARAGE_OPEN ? F("OPEN") : F("CLOSED"));
  Serial.print(F("ir_map="));
  Serial.print(manualIrMapHasAnyCode() ? F("MANUAL") : F("EMPTY"));
  Serial.print(F(" ir_actions="));
  Serial.println(IR_REMOTE_ACTIONS_ENABLED ? F("ENABLED") : F("SCAN_ONLY"));
  Serial.println(F(""));
}

void updateDisplay() {
  char line[22];

  if (!envSensorOk) {
    oledPrintAt(0, 0, "SHT31 ERROR");

    snprintf(line, sizeof(line), "FAN:%s %s", fanModeName(fanMode), fanLevelName(currentFanLevel));
    oledPrintAt(2, 0, line);
  } else if (!envReadyForAuto()) {
    snprintf(line, sizeof(line), "T:%d.%dC WAIT",
             (int)lastTemperatureC,
             abs((int)(lastTemperatureC * 10) % 10));
    oledPrintAt(0, 0, line);

    snprintf(line, sizeof(line), "FAN:%s %s", fanModeName(fanMode), fanLevelName(currentFanLevel));
    oledPrintAt(2, 0, line);
  } else {
    snprintf(line, sizeof(line), "T:%d.%dC H:%d%%",
             (int)lastTemperatureC,
             abs((int)(lastTemperatureC * 10) % 10),
             (int)lastHumidity);
    oledPrintAt(0, 0, line);

    snprintf(line, sizeof(line), "FAN:%s %s", fanModeName(fanMode), fanLevelName(currentFanLevel));
    oledPrintAt(2, 0, line);
  }

  snprintf(line, sizeof(line), "L:%s %s A%d",
           lightModeName(lightMode),
           ledShouldBeOn(lastLight) ? "ON" : "OFF",
           lastLight.analogRaw);
  oledPrintAt(4, 0, line);

  snprintf(line, sizeof(line), "G:%s M:%s",
           garageState == GARAGE_OPEN ? "OPEN" : "CLOS",
           systemModeName(systemMode));
  oledPrintAt(6, 0, line);
}

void applyFanControl() {
  FanLevel target = levelForMode(fanMode, lastTemperatureC, envReadyForAuto());
  setFanLevel(target);
}

void handleRemoteButton(RemoteButton button) {
  unsigned long now = millis();
  if (button == lastRemoteButton && now - lastRemoteActionMs < REMOTE_ACTION_DEBOUNCE_MS) {
    return;
  }
  lastRemoteButton = button;
  lastRemoteActionMs = now;

  Serial.print(F("REMOTE_BUTTON="));
  Serial.println(buttonName(button));
  Serial.print(F("REMOTE_ACTION="));
  Serial.println(remoteActionName(button));

  switch (button) {
    case BUTTON_OK:
      printStatus();
      break;
    case BUTTON_UP:
      openGarage();
      break;
    case BUTTON_DOWN:
      closeGarage();
      break;
    case BUTTON_LEFT:
      lightMode = LIGHT_MODE_FORCE_OFF;
      break;
    case BUTTON_RIGHT:
      lightMode = LIGHT_MODE_FORCE_ON;
      break;
    case BUTTON_0:
      printStatus();
      break;
    case BUTTON_1:
      lightMode = LIGHT_MODE_AUTO;
      break;
    case BUTTON_2:
      lightMode = LIGHT_MODE_FORCE_ON;
      break;
    case BUTTON_3:
      lightMode = LIGHT_MODE_FORCE_OFF;
      break;
    case BUTTON_4:
      fanMode = FAN_MODE_AUTO;
      break;
    case BUTTON_5:
      fanMode = FAN_MODE_FORCE_OFF;
      break;
    case BUTTON_6:
      fanMode = FAN_MODE_FORCE_LOW;
      break;
    case BUTTON_7:
      fanMode = FAN_MODE_FORCE_MEDIUM;
      break;
    case BUTTON_8:
      fanMode = FAN_MODE_FORCE_HIGH;
      break;
    case BUTTON_9:
      resetHomeOutputs();
      break;
    case BUTTON_STAR:
      setSystemMode(SYSTEM_MODE_HOME, "remote");
      break;
    case BUTTON_HASH:
      setSystemMode(SYSTEM_MODE_SAFE, "remote");
      break;
    case BUTTON_UNKNOWN:
    case BUTTON_NONE:
    default:
      Serial.println(F("REMOTE_UNKNOWN: check IR_SCAN and update MANUAL_IR_MAP if needed."));
      break;
  }

  applyFanControl();
  lastLight = readLight();
  updateLedRing(lastLight);
  updateDisplay();
}

void handleIrRemote() {
  uint32_t rawCode = 0;
  bool repeat = false;
  if (!readNecCode(rawCode, repeat)) {
    return;
  }

  RemoteButton button = buttonForIrCode(rawCode);
  uint32_t commonCode = necToCommonOrder(rawCode);
  uint32_t normalizedCode = normalizedNecCode(rawCode);
  uint32_t low24Code = rawCode & 0x00FFFFFFUL;

  Serial.print(F("IR_SCAN RAW="));
  printHexFixed(rawCode, 8);
  Serial.print(F(" COMMON="));
  printHexFixed(commonCode, 8);
  Serial.print(F(" NORM24="));
  printHexFixed(normalizedCode, 6);
  Serial.print(F(" LOW24="));
  printHexFixed(low24Code, 6);
  Serial.print(F(" REPEAT="));
  Serial.print(repeat ? F("1") : F("0"));
  Serial.print(F(" BUTTON="));
  Serial.print(buttonName(button));
  Serial.print(F(" ACTION="));
  Serial.print(remoteActionName(button));
  Serial.print(F(" ACTIONS="));
  Serial.println(IR_REMOTE_ACTIONS_ENABLED ? F("ON") : F("OFF"));

  if (!IR_REMOTE_ACTIONS_ENABLED || repeat) {
    return;
  }

  if (button == BUTTON_UNKNOWN || button == BUTTON_NONE) {
    return;
  }

  handleRemoteButton(button);
}

void readSensorsIfDue() {
  unsigned long now = millis();
  if (now - lastSensorReadMs < SENSOR_READ_INTERVAL_MS) {
    return;
  }
  lastSensorReadMs = now;

  float temperatureC = 0.0;
  float humidity = 0.0;
  if (readSht31(temperatureC, humidity)) {
    lastTemperatureC = temperatureC;
    lastHumidity = humidity;
    envSensorOk = true;
    if (consecutiveEnvOk < 255) {
      consecutiveEnvOk++;
    }
  } else {
    envSensorOk = false;
    consecutiveEnvOk = 0;
    Serial.print(F("SHT31_READ_FAILED addr="));
    printHexFixed(sht31Address, 2);
    Serial.print(F(" err="));
    Serial.println(sht31LastError);
  }

  lastLight = readLight();
  applyFanControl();
  updateDisplay();

  Serial.print(F("TEMP="));
  if (envSensorOk) {
    Serial.print(lastTemperatureC, 1);
    Serial.print(F("C HUM="));
    Serial.print(lastHumidity, 1);
    Serial.print(F("%"));
    Serial.print(F(" SHT_STABLE="));
    Serial.print(envReadyForAuto() ? F("1") : F("0"));
  } else {
    Serial.print(F("ERROR HUM=ERROR"));
  }
  Serial.print(F(" FAN="));
  Serial.print(fanLevelName(currentFanLevel));
  Serial.print(F(" LIGHT="));
  Serial.print(lastLight.dark ? F("DARK") : F("BRIGHT"));
  Serial.print(F(" LIGHT_AO="));
  Serial.println(lastLight.analogRaw);
}

void updateLedIfDue() {
  unsigned long now = millis();
  if (now - lastLedUpdateMs < LED_UPDATE_INTERVAL_MS) {
    return;
  }
  lastLedUpdateMs = now;

  LightReading reading = readLight();
  if (reading.dark != lastLight.dark ||
      reading.doState != lastLight.doState ||
      abs(reading.analogRaw - lastLight.analogRaw) >= LIGHT_AO_DISPLAY_DELTA) {
    lastLight = reading;
    updateDisplay();
  } else {
    lastLight = reading;
  }
  updateLedRing(lastLight);
}

void uppercaseCommand(char* text) {
  for (byte i = 0; text[i] != '\0'; i++) {
    if (text[i] >= 'a' && text[i] <= 'z') {
      text[i] = text[i] - 'a' + 'A';
    }
  }
}

void refreshLightOutputs() {
  lastLight = readLight();
  updateLedRing(lastLight);
  updateDisplay();
}

void resetHomeOutputs() {
  closeGarage();
  lightMode = LIGHT_MODE_AUTO;
  fanMode = FAN_MODE_FORCE_OFF;
  applyFanControl();
  refreshLightOutputs();
  Serial.println(F("SCENE_RESET_DONE"));
}

void setSystemMode(SystemMode mode, const char* source) {
  systemMode = mode;
  Serial.print(F("SYSTEM_MODE="));
  Serial.print(systemModeName(systemMode));
  Serial.print(F(" source="));
  Serial.println(source);

  if (systemMode == SYSTEM_MODE_SAFE) {
    resetHomeOutputs();
  } else {
    updateDisplay();
  }
}

void trimCommand(char* text) {
  byte start = 0;
  while (text[start] == ' ' || text[start] == '\t') {
    start++;
  }

  if (start > 0) {
    memmove(text, text + start, strlen(text + start) + 1);
  }

  int end = (int)strlen(text) - 1;
  while (end >= 0 && (text[end] == ' ' || text[end] == '\t')) {
    text[end] = '\0';
    end--;
  }
}

bool stripPrefix(char* text, const char* prefix) {
  size_t prefixLength = strlen(prefix);
  if (strncmp(text, prefix, prefixLength) != 0) {
    return false;
  }

  memmove(text, text + prefixLength, strlen(text + prefixLength) + 1);
  trimCommand(text);
  return true;
}

void printCommandHelp() {
  Serial.println(F("COMMANDS: STATUS, LED_TEST, LIGHT_ON, LIGHT_OFF, LIGHT_AUTO"));
  Serial.println(F("COMMANDS: FAN_AUTO, FAN_OFF, FAN_LOW, FAN_MED, FAN_HIGH"));
  Serial.println(F("COMMANDS: GARAGE_OPEN, GARAGE_CLOSE"));
  Serial.println(F("COMMANDS: SHT_TEST, LIGHT_CAL"));
  Serial.println(F("COMMANDS: MODE_HOME, MODE_SAFE, SCENE_RESET"));
  Serial.println(F("VOICE: prefix ASRPRO commands with V:, for example V:LIGHT_ON"));
  Serial.println(F("COMMANDS: IR_SCAN, IR_MAP, HELP"));
}

void processSerialCommand(char* command) {
  trimCommand(command);
  uppercaseCommand(command);

  if (strcmp(command, "") == 0) {
    return;
  }

  bool voiceCommand = false;
  if (stripPrefix(command, "VOICE:") || stripPrefix(command, "ASR:") || stripPrefix(command, "V:")) {
    voiceCommand = true;
  }

  if (strcmp(command, "") == 0) {
    return;
  }

  if (voiceCommand) {
    Serial.print(F("VOICE_COMMAND="));
    Serial.println(command);

    if (systemMode != SYSTEM_MODE_HOME && strcmp(command, "MODE_SAFE") != 0) {
      Serial.print(F("VOICE_IGNORED mode="));
      Serial.print(systemModeName(systemMode));
      Serial.print(F(" command="));
      Serial.println(command);
      return;
    }
  }

  if (strcmp(command, "HELP") == 0) {
    printCommandHelp();
    return;
  }
  if (strcmp(command, "STATUS") == 0) {
    printStatus();
    return;
  }
  if (strcmp(command, "SHT_TEST") == 0 || strcmp(command, "SHT31_TEST") == 0) {
    runSht31Test();
    return;
  }
  if (strcmp(command, "LIGHT_CAL") == 0 || strcmp(command, "LIGHT_STATUS") == 0) {
    refreshLightOutputs();
    printLightSensor();
    return;
  }
  if (strcmp(command, "MODE_HOME") == 0) {
    if (voiceCommand && systemMode != SYSTEM_MODE_HOME) {
      Serial.println(F("VOICE_MODE_HOME_DENIED"));
      return;
    }
    setSystemMode(SYSTEM_MODE_HOME, voiceCommand ? "voice" : "serial");
    return;
  }
  if (strcmp(command, "MODE_SAFE") == 0) {
    setSystemMode(SYSTEM_MODE_SAFE, voiceCommand ? "voice" : "serial");
    return;
  }
  if (strcmp(command, "SCENE_RESET") == 0 || strcmp(command, "RESET_HOME") == 0) {
    resetHomeOutputs();
    return;
  }
  if (strcmp(command, "LED_TEST") == 0) {
    Serial.println(F("LED_TEST D5"));
    runLedSelfTest();
    refreshLightOutputs();
    return;
  }
  if (strcmp(command, "LIGHT_ON") == 0) {
    lightMode = LIGHT_MODE_FORCE_ON;
    refreshLightOutputs();
    Serial.println(F("LIGHT_MODE=ON"));
    return;
  }
  if (strcmp(command, "LIGHT_OFF") == 0) {
    lightMode = LIGHT_MODE_FORCE_OFF;
    refreshLightOutputs();
    Serial.println(F("LIGHT_MODE=OFF"));
    return;
  }
  if (strcmp(command, "LIGHT_AUTO") == 0) {
    lightMode = LIGHT_MODE_AUTO;
    refreshLightOutputs();
    Serial.println(F("LIGHT_MODE=AUTO"));
    return;
  }
  if (strcmp(command, "FAN_AUTO") == 0) {
    fanMode = FAN_MODE_AUTO;
    applyFanControl();
    updateDisplay();
    Serial.println(F("FAN_MODE=AUTO"));
    return;
  }
  if (strcmp(command, "FAN_OFF") == 0) {
    fanMode = FAN_MODE_FORCE_OFF;
    applyFanControl();
    updateDisplay();
    Serial.println(F("FAN_MODE=OFF"));
    return;
  }
  if (strcmp(command, "FAN_LOW") == 0) {
    fanMode = FAN_MODE_FORCE_LOW;
    applyFanControl();
    updateDisplay();
    Serial.println(F("FAN_MODE=LOW"));
    return;
  }
  if (strcmp(command, "FAN_MED") == 0 || strcmp(command, "FAN_MEDIUM") == 0) {
    fanMode = FAN_MODE_FORCE_MEDIUM;
    applyFanControl();
    updateDisplay();
    Serial.println(F("FAN_MODE=MED"));
    return;
  }
  if (strcmp(command, "FAN_HIGH") == 0) {
    fanMode = FAN_MODE_FORCE_HIGH;
    applyFanControl();
    updateDisplay();
    Serial.println(F("FAN_MODE=HIGH"));
    return;
  }
  if (strcmp(command, "GARAGE_OPEN") == 0) {
    openGarage();
    updateDisplay();
    return;
  }
  if (strcmp(command, "GARAGE_CLOSE") == 0) {
    closeGarage();
    updateDisplay();
    return;
  }
  if (strcmp(command, "IR_SCAN") == 0 || strcmp(command, "IR_CODES") == 0) {
    printIrScanHelp();
    return;
  }
  if (strcmp(command, "IR_MAP") == 0) {
    printIrMap();
    return;
  }

  Serial.print(F("UNKNOWN_COMMAND="));
  Serial.println(command);
  printCommandHelp();
}

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      serialBuffer[serialBufferLength] = '\0';
      processSerialCommand(serialBuffer);
      serialBufferLength = 0;
      continue;
    }

    if (serialBufferLength < SERIAL_BUFFER_SIZE - 1) {
      serialBuffer[serialBufferLength++] = c;
      lastSerialByteMs = millis();
    } else {
      serialBufferLength = 0;
      Serial.println(F("SERIAL_BUFFER_OVERFLOW"));
    }
  }

  if (serialBufferLength > 0 &&
      millis() - lastSerialByteMs > SERIAL_COMMAND_IDLE_FLUSH_MS) {
    serialBuffer[serialBufferLength] = '\0';
    processSerialCommand(serialBuffer);
    serialBufferLength = 0;
  }
}

void setup() {
  pinMode(IR_PIN, INPUT);
  pinMode(FAN_DIR_PIN, OUTPUT);
  pinMode(FAN_PWM_PIN, OUTPUT);
  pinMode(GARAGE_SERVO_PIN, OUTPUT);
  pinMode(SPARE_PIN, INPUT_PULLUP);
  pinMode(STATUS_LED_PIN, OUTPUT);
  pinMode(LIGHT_DO_PIN, INPUT);
  pinMode(LIGHT_AO_PIN, INPUT);

  Serial.begin(9600);
  Wire.begin();
  Wire.setClock(100000);
  detectSht31();
  lastLight = readLight();

  setFanLevel(FAN_LEVEL_OFF);
  digitalWrite(GARAGE_SERVO_PIN, LOW);
  closeGarage();

  if (LED_RING_INSTALLED) {
    pixels.begin();
    pixels.setBrightness(LED_GLOBAL_BRIGHTNESS);
    pixels.clear();
    pixels.show();
    runLedSelfTest();
  } else {
    pinMode(LED_PIN, INPUT);
  }

  oledInit();
  oledPrintAt(0, 0, "SMART HOME");
  oledPrintAt(2, 0, "ENV GARAGE");
  oledPrintAt(4, 0, "IR READY");

  Serial.println(F(""));
  Serial.println(F("UNO environment + light + garage integration started."));
  Serial.println(F("SHT31 I2C A4/A5 enabled; fan starts in OFF mode. Press remote 4 for AUTO."));
  Serial.println(F("Light sensor DO A0 + AO A2, LED DIN D5, garage servo D11."));
  Serial.print(F("SHT31_DETECT addr="));
  printHexFixed(sht31Address, 2);
  Serial.print(F(" found="));
  Serial.println(sht31Detected ? F("1") : F("0"));
  Serial.println(F("IR receiver D2."));
  Serial.println(LED_RING_INSTALLED ? F("LED ring output enabled on D5.") : F("LED ring output disabled by config."));
  Serial.println(F("ASRPRO voice bridge can send V: commands over Serial at 9600 baud."));
  Serial.println(F("Voice commands are accepted only in HOME mode; MODE_SAFE disables V: commands."));
  printIrScanHelp();
  printCommandHelp();
  printStatus();
}

void loop() {
  handleSerialCommands();
  handleIrRemote();
  readSensorsIfDue();
  updateLedIfDue();
}
