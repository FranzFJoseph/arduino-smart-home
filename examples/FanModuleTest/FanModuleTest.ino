// Temperature-controlled fan with 1.30" 7-pin SPI OLED display.
//
// Wiring through the sensor expansion board:
//   Fan INA -> D7 S / SIG
//   Fan INB -> D6 S / SIG
//   Fan VCC -> V / 5V
//   Fan GND -> G / GND
//   DHT11 OUT/S -> D5 S / SIG
//   DHT11 VCC/+ -> V / 5V
//   DHT11 GND/- -> G / GND
//   OLED SCK -> D3 S / SIG
//   OLED SDA -> D4 S / SIG
//   OLED RES/RST -> D8 S / SIG
//   OLED DC  -> D9 S / SIG
//   OLED CS  -> D10 S / SIG
//   OLED VCC/VDD -> V / 5V
//   OLED GND/VSS -> G / GND

#include <avr/pgmspace.h>
#include <string.h>
#include <dht.h>  // DHTlib by Rob Tillaart

const int FAN_DIR_PIN = 7;   // Fan INA. Kept LOW because the previous direction was reversed.
const int FAN_PWM_PIN = 6;   // Fan INB. D6 supports PWM on Arduino UNO.
const int DHT11_PIN = 5;

const int OLED_SCK_PIN = 3;
const int OLED_SDA_PIN = 4;
const int OLED_RES_PIN = 8;
const int OLED_DC_PIN = 9;
const int OLED_CS_PIN = 10;
const uint8_t OLED_COLUMN_OFFSET = 2; // SH1106 128x64 common offset.

const float TEMP_LOW_ON = 24.0;
const float TEMP_MEDIUM_ON = 28.0;
const float TEMP_HIGH_ON = 32.0;

const int FAN_OFF_PWM = 0;
const int FAN_LOW_PWM = 110;
const int FAN_MEDIUM_PWM = 175;
const int FAN_HIGH_PWM = 255;

const unsigned long READ_INTERVAL_MS = 2000;

dht DHT;
unsigned long lastReadAt = 0;

enum FanLevel {
  FAN_OFF,
  FAN_LOW,
  FAN_MEDIUM,
  FAN_HIGH
};

FanLevel currentLevel = FAN_OFF;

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
    case FAN_LOW:
      return "LOW";
    case FAN_MEDIUM:
      return "MEDIUM";
    case FAN_HIGH:
      return "HIGH";
    case FAN_OFF:
    default:
      return "OFF";
  }
}

FanLevel levelForTemperature(float temperatureC) {
  if (temperatureC >= TEMP_HIGH_ON) {
    return FAN_HIGH;
  }
  if (temperatureC >= TEMP_MEDIUM_ON) {
    return FAN_MEDIUM;
  }
  if (temperatureC >= TEMP_LOW_ON) {
    return FAN_LOW;
  }
  return FAN_OFF;
}

int pwmForLevel(FanLevel level) {
  switch (level) {
    case FAN_LOW:
      return FAN_LOW_PWM;
    case FAN_MEDIUM:
      return FAN_MEDIUM_PWM;
    case FAN_HIGH:
      return FAN_HIGH_PWM;
    case FAN_OFF:
    default:
      return FAN_OFF_PWM;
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

void oledWriteChar(char c) {
  const uint8_t* glyph = glyphForChar(c);
  for (uint8_t i = 0; i < 5; i++) {
    oledData(pgm_read_byte(glyph + i));
  }
  oledData(0x00);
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
    0xAE,
    0xD5, 0x80,
    0xA8, 0x3F,
    0xD3, 0x00,
    0x40,
    0x8D, 0x14,
    0x20, 0x02,
    0xA0,
    0xC8,
    0xDA, 0x12,
    0x81, 0x66,
    0xD9, 0xF1,
    0xDB, 0x30,
    0xA4,
    0xA6,
    0xAF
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
  int pwm = pwmForLevel(level);

  if (pwm == 0) {
    digitalWrite(FAN_DIR_PIN, LOW);
    digitalWrite(FAN_PWM_PIN, LOW);
  } else {
    digitalWrite(FAN_DIR_PIN, LOW);
    analogWrite(FAN_PWM_PIN, pwm);
  }

  currentLevel = level;
}

void printStatus(float temperatureC, float humidity, FanLevel level) {
  Serial.print("Temp: ");
  Serial.print(temperatureC, 1);
  Serial.print(" C, Humidity: ");
  Serial.print(humidity, 1);
  Serial.print(" %, Fan: ");
  Serial.print(fanLevelName(level));
  Serial.print(", PWM: ");
  Serial.println(pwmForLevel(level));
}

void updateDisplay(float temperatureC, float humidity, FanLevel level) {
  char value[8];
  char line[22];

  dtostrf(temperatureC, 4, 1, value);
  snprintf(line, sizeof(line), "TEMP:%s C", value);
  oledPrintAt(0, 0, line);

  dtostrf(humidity, 4, 1, value);
  snprintf(line, sizeof(line), "HUM :%s %%", value);
  oledPrintAt(2, 0, line);

  snprintf(line, sizeof(line), "FAN :%s", fanLevelName(level));
  oledPrintAt(4, 0, line);

  snprintf(line, sizeof(line), "PWM :%d", pwmForLevel(level));
  oledPrintAt(6, 0, line);
}

void setup() {
  pinMode(FAN_DIR_PIN, OUTPUT);
  pinMode(FAN_PWM_PIN, OUTPUT);
  setFanLevel(FAN_OFF);

  Serial.begin(9600);
  oledInit();
  oledPrintAt(0, 0, "SMART HOME");
  oledPrintAt(2, 0, "FAN READY");

  Serial.println("Temperature fan controller with OLED started.");
}

void loop() {
  unsigned long now = millis();
  if (now - lastReadAt < READ_INTERVAL_MS) {
    return;
  }
  lastReadAt = now;

  int readResult = DHT.read11(DHT11_PIN);
  if (readResult != 0) {
    setFanLevel(FAN_OFF);
    Serial.print("DHT11 read failed, code: ");
    Serial.println(readResult);
    oledPrintAt(0, 0, "DHT11 ERROR");
    oledPrintAt(2, 0, "FAN :OFF");
    oledPrintAt(4, 0, "CHECK D5");
    oledClearLine(6);
    return;
  }

  float temperatureC = DHT.temperature;
  float humidity = DHT.humidity;
  FanLevel targetLevel = levelForTemperature(temperatureC);

  setFanLevel(targetLevel);
  printStatus(temperatureC, humidity, targetLevel);
  updateDisplay(temperatureC, humidity, targetLevel);
}
