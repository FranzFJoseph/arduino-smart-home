// UNO door-access integration.
//
// Implemented:
//   - 4x4 matrix keypad PIN entry.
//   - RC522 RFID card authorization on SPI. See docs/wiring.md for voltage levels.
//   - TM1637 4-digit status display.
//   - Face-recognition trigger button placeholder on D8.
//   - PIR detection disabled by current architecture decision.
//   - Door servo directly driven from D2 with timed pulses.
//   - USB Serial authorization entry for future face, fingerprint,
//     voiceprint, and backend modules.
//   - SAFE/HOME access mode: direct remote OPEN only works in HOME mode.

#include <EEPROM.h>
#include <MFRC522.h>
#include <SPI.h>
#include <Wire.h>
#include <string.h>

const byte NO_PIN = 255;

const byte I2C_SDA_PIN = A4;
const byte I2C_SCL_PIN = A5;

const bool SERVO_USE_PCA9685 = false;
const byte SERVO_PIN = 2;
const byte PCA9685_ADDRESS = 0x40;
const byte PCA9685_SERVO_CHANNEL = 0;
const unsigned int PCA9685_PWM_FREQ_HZ = 50;
const unsigned long PCA9685_OSCILLATOR_HZ = 25000000UL;
const byte PCA9685_MODE1_REG = 0x00;
const byte PCA9685_MODE2_REG = 0x01;
const byte PCA9685_LED0_ON_L_REG = 0x06;
const byte PCA9685_PRESCALE_REG = 0xFE;
const byte PCA9685_MODE1_RESTART = 0x80;
const byte PCA9685_MODE1_SLEEP = 0x10;
const byte PCA9685_MODE1_AI = 0x20;
const byte PCA9685_MODE2_OUTDRV = 0x04;

const byte KEY_LINE_COUNT = 8;
const bool KEYPAD_USE_PCF8574 = true;
const byte PCF8574_ADDRESS = 0x20;
const byte keyPins[KEY_LINE_COUNT] = {
  3, 4, 5, 6, 7, 8, A0, A1
};
const byte keyExpanderBits[KEY_LINE_COUNT] = {
  0, 1, 2, 3, 4, 5, 6, 7
};

const byte DISPLAY_CLK_PIN = 4;
const byte DISPLAY_DIO_PIN = 3;

const bool RFID_ENABLED = true;
const byte RFID_SS_PIN = 10;
const byte RFID_RST_PIN = MFRC522::UNUSED_PIN; // Wire RC522 RST to 3.3V.
const byte RFID_MAX_UID_SIZE = 10;
const byte RFID_MAX_AUTH_CARDS = 6;

const byte SPI_MOSI_PIN = 11;
const byte SPI_MISO_PIN = 12;
const byte SPI_SCK_PIN = 13;

const byte ACTIVE_BUZZER_PIN = A2;
const byte FACE_TRIGGER_BUTTON_PIN = 8;
const byte PIR_SENSOR_PIN = NO_PIN;
const byte FACE_BUTTON_ACTIVE_LEVEL = HIGH;
const byte PIR_ACTIVE_LEVEL = HIGH;
const bool PIR_SHOW_ON_DISPLAY = false;

// DS1302 idle clock display was sacrificed so RFID can use D10-D13.
const bool RTC_ENABLED = false;
const byte RTC_RST_PIN = NO_PIN;
const byte RTC_DAT_PIN = NO_PIN;
const byte RTC_CLK_PIN = NO_PIN;

const byte BUZZER_ACTIVE_LEVEL = LOW;
const byte BUZZER_IDLE_LEVEL = (BUZZER_ACTIVE_LEVEL == LOW) ? HIGH : LOW;

const byte DISPLAY_BRIGHTNESS = 5;
const byte PASSWORD_LENGTH = 4;
const unsigned long DISPLAY_STATUS_HOLD_MS = 1800;
const unsigned long DISPLAY_REFRESH_MS = 1000;
const unsigned long RFID_SCAN_GAP_MS = 450;
const unsigned long FACE_BUTTON_DEBOUNCE_MS = 450;
const unsigned long PIR_CLEAR_DELAY_MS = 8000;
const unsigned long RFID_ENROLL_TIMEOUT_MS = 30000;

const int EEPROM_PASSWORD_ADDR = 64;
const int EEPROM_MARKER_ADDR = 74;
const byte EEPROM_MARKER = 0xD6;

const int EEPROM_SERVO_MARKER_ADDR = 80;
const int EEPROM_SERVO_CLOSED_ADDR = 81;
const int EEPROM_SERVO_OPEN_ADDR = 82;
const byte EEPROM_SERVO_MARKER = 0x53;

const int RFID_EEPROM_MAGIC_ADDR = 200;
const int RFID_EEPROM_VERSION_ADDR = 201;
const int RFID_EEPROM_COUNT_ADDR = 202;
const int RFID_EEPROM_RECORD_START = 208;
const byte RFID_EEPROM_RECORD_SIZE = 1 + RFID_MAX_UID_SIZE;
const byte RFID_EEPROM_MAGIC = 0xA5;
const byte RFID_EEPROM_VERSION = 0x01;

const int DEFAULT_SERVO_CLOSED_ANGLE = 90;
const int DEFAULT_SERVO_OPEN_ANGLE = 0;
const int MAX_SERVO_TRAVEL_DEGREES = 90;
const int SERVO_MIN_PULSE_US = 500;
const int SERVO_MAX_PULSE_US = 2480;
const unsigned long SERVO_MOVE_MS = 800;
const unsigned long DOOR_HOLD_MS = 3500;

MFRC522 rfid(RFID_SS_PIN, RFID_RST_PIN);

char currentPassword[PASSWORD_LENGTH + 1] = "1234";
char inputBuffer[PASSWORD_LENGTH + 1] = "";
byte inputLength = 0;
bool doorOpen = false;
int servoClosedAngle = DEFAULT_SERVO_CLOSED_ANGLE;
int servoOpenAngle = DEFAULT_SERVO_OPEN_ANGLE;

enum LockMode {
  MODE_IDLE,
  MODE_UNLOCK_INPUT,
  MODE_CHANGE_OLD_WAIT,
  MODE_CHANGE_OLD_INPUT,
  MODE_CHANGE_NEW_WAIT,
  MODE_CHANGE_NEW_INPUT
};

LockMode mode = MODE_IDLE;

enum AccessSystemMode {
  ACCESS_MODE_SAFE,
  ACCESS_MODE_HOME
};

AccessSystemMode accessSystemMode = ACCESS_MODE_SAFE;

struct KeyPair {
  byte lineA;
  byte lineB;
  char key;
};

const KeyPair KEY_MAP[] = {
  {4, 8, '1'}, {3, 8, '2'}, {2, 8, '3'}, {1, 8, 'A'},
  {4, 7, '4'}, {3, 7, '5'}, {2, 7, '6'}, {1, 7, 'B'},
  {4, 6, '7'}, {3, 6, '8'}, {2, 6, '9'}, {1, 6, 'C'},
  {4, 5, '*'}, {3, 5, '0'}, {2, 5, '#'}, {1, 5, 'D'}
};

struct CardUid {
  byte size;
  byte bytes[RFID_MAX_UID_SIZE];
};

CardUid authorizedCards[RFID_MAX_AUTH_CARDS];
byte authorizedCount = 0;
bool enrollNextCard = false;
unsigned long enrollDeadlineMs = 0;
unsigned long lastCardReadMs = 0;

struct RtcTime {
  byte second;
  byte minute;
  byte hour;
  byte day;
  byte month;
  byte year;
};

bool rtcOk = false;
RtcTime lastRtcTime = {0, 0, 12, 1, 1, 26};
unsigned long lastClockRefreshMs = 0;
unsigned long displayHoldUntilMs = 0;
bool lastFaceButtonState = false;
bool lastPirState = false;
bool faceTriggerActive = false;
unsigned long lastFaceButtonAt = 0;
unsigned long pirClearDeadlineMs = 0;

char lastPhysicalKey = 0;
unsigned long lastKeyAt = 0;
bool pcf8574Ok = false;
bool pca9685Ok = false;
byte pcf8574State = 0xFF;

char currentDisplayText[5] = "----";
bool currentDisplayIsDashes = true;

const byte SEG_BLANK = 0x00;
const byte SEG_DASH = 0x40;
const byte SEG_ALL = 0x7F;
const byte SEG_DIGITS[10] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66,
  0x6D, 0x7D, 0x07, 0x7F, 0x6F
};
const byte TM1637_PULSE_US = 20;

const byte SERIAL_BUFFER_SIZE = 80;
char serialBuffer[SERIAL_BUFFER_SIZE];
byte serialLength = 0;
bool keypadEnabled = true;

bool i2cDevicePresent(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool i2cWrite8(byte address, byte reg, byte value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool i2cRead8(byte address, byte reg, byte &value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom((int)address, 1) != 1) {
    return false;
  }

  value = Wire.read();
  return true;
}

bool pcf8574Write(byte value) {
  pcf8574State = value;
  Wire.beginTransmission(PCF8574_ADDRESS);
  Wire.write(value);
  pcf8574Ok = (Wire.endTransmission() == 0);
  return pcf8574Ok;
}

bool pcf8574Read(byte &value) {
  if (Wire.requestFrom((int)PCF8574_ADDRESS, 1) != 1) {
    pcf8574Ok = false;
    return false;
  }

  value = Wire.read();
  return true;
}

void pcf8574ReleaseAll() {
  pcf8574Write(0xFF);
}

bool pcf8574Begin() {
  pcf8574Ok = i2cDevicePresent(PCF8574_ADDRESS);
  if (pcf8574Ok) {
    pcf8574ReleaseAll();
  }
  return pcf8574Ok;
}

void releaseAllKeyLines() {
  if (KEYPAD_USE_PCF8574) {
    pcf8574ReleaseAll();
    return;
  }

  for (byte i = 0; i < KEY_LINE_COUNT; i++) {
    pinMode(keyPins[i], INPUT_PULLUP);
  }
}

bool detectPressedPairDirect(byte &lineA, byte &lineB) {
  for (byte drive = 0; drive < KEY_LINE_COUNT; drive++) {
    pinMode(keyPins[drive], OUTPUT);
    digitalWrite(keyPins[drive], LOW);
    delayMicroseconds(50);

    for (byte read = 0; read < KEY_LINE_COUNT; read++) {
      if (read == drive) {
        continue;
      }

      if (digitalRead(keyPins[read]) == LOW) {
        lineA = drive + 1;
        lineB = read + 1;
        if (lineA > lineB) {
          byte temp = lineA;
          lineA = lineB;
          lineB = temp;
        }
        releaseAllKeyLines();
        return true;
      }
    }

    pinMode(keyPins[drive], INPUT_PULLUP);
  }

  releaseAllKeyLines();
  return false;
}

bool detectPressedPairPcf8574(byte &lineA, byte &lineB) {
  if (!pcf8574Ok) {
    return false;
  }

  pcf8574ReleaseAll();

  for (byte drive = 0; drive < KEY_LINE_COUNT; drive++) {
    byte driveMask = 0xFF;
    driveMask &= ~(1 << keyExpanderBits[drive]);
    if (!pcf8574Write(driveMask)) {
      pcf8574ReleaseAll();
      return false;
    }

    delayMicroseconds(90);

    byte value = 0xFF;
    if (!pcf8574Read(value)) {
      pcf8574ReleaseAll();
      return false;
    }

    for (byte read = 0; read < KEY_LINE_COUNT; read++) {
      if (read == drive) {
        continue;
      }

      if ((value & (1 << keyExpanderBits[read])) == 0) {
        lineA = drive + 1;
        lineB = read + 1;
        if (lineA > lineB) {
          byte temp = lineA;
          lineA = lineB;
          lineB = temp;
        }
        pcf8574ReleaseAll();
        return true;
      }
    }
  }

  pcf8574ReleaseAll();
  return false;
}

bool detectPressedPair(byte &lineA, byte &lineB) {
  releaseAllKeyLines();

  if (KEYPAD_USE_PCF8574) {
    return detectPressedPairPcf8574(lineA, lineB);
  }

  return detectPressedPairDirect(lineA, lineB);
}

char keyForPair(byte lineA, byte lineB) {
  for (byte i = 0; i < sizeof(KEY_MAP) / sizeof(KEY_MAP[0]); i++) {
    if (KEY_MAP[i].lineA == lineA && KEY_MAP[i].lineB == lineB) {
      return KEY_MAP[i].key;
    }
  }
  return 0;
}

char readKeyOnce() {
  if (!keypadEnabled) {
    lastPhysicalKey = 0;
    releaseAllKeyLines();
    return 0;
  }

  byte lineA = 0;
  byte lineB = 0;

  if (!detectPressedPair(lineA, lineB)) {
    lastPhysicalKey = 0;
    return 0;
  }

  char key = keyForPair(lineA, lineB);
  unsigned long now = millis();
  if (key == 0 || key == lastPhysicalKey || now - lastKeyAt < 80) {
    lastPhysicalKey = key;
    return 0;
  }

  lastPhysicalKey = key;
  lastKeyAt = now;
  return key;
}

void tmDelay() {
  delayMicroseconds(TM1637_PULSE_US);
}

void tmDriveLow(byte pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
}

void tmReleaseHigh(byte pin) {
  digitalWrite(pin, HIGH);
  pinMode(pin, INPUT_PULLUP);
}

void tmStartPins(byte clkPin, byte dioPin) {
  tmReleaseHigh(dioPin);
  tmReleaseHigh(clkPin);
  tmDelay();
  tmDriveLow(dioPin);
  tmDelay();
  tmDriveLow(clkPin);
}

void tmStopPins(byte clkPin, byte dioPin) {
  tmDriveLow(clkPin);
  tmDelay();
  tmDriveLow(dioPin);
  tmDelay();
  tmReleaseHigh(clkPin);
  tmDelay();
  tmReleaseHigh(dioPin);
  tmDelay();
}

bool tmWriteBytePins(byte clkPin, byte dioPin, byte value) {
  for (byte i = 0; i < 8; i++) {
    tmDriveLow(clkPin);
    if (value & 0x01) {
      tmReleaseHigh(dioPin);
    } else {
      tmDriveLow(dioPin);
    }
    tmDelay();
    tmReleaseHigh(clkPin);
    tmDelay();
    value >>= 1;
  }

  tmDriveLow(clkPin);
  tmReleaseHigh(dioPin);
  tmDelay();
  tmReleaseHigh(clkPin);
  tmDelay();
  bool acknowledged = (digitalRead(dioPin) == LOW);
  tmDriveLow(clkPin);
  tmDriveLow(dioPin);
  return acknowledged;
}

void tmStart() {
  tmStartPins(DISPLAY_CLK_PIN, DISPLAY_DIO_PIN);
}

void tmStop() {
  tmStopPins(DISPLAY_CLK_PIN, DISPLAY_DIO_PIN);
}

bool tmWriteByte(byte value) {
  return tmWriteBytePins(DISPLAY_CLK_PIN, DISPLAY_DIO_PIN, value);
}

byte tmDisplayRawPins(const byte segments[4], byte clkPin, byte dioPin, byte brightness) {
  byte ackMask = 0;
  byte ackIndex = 0;

  tmStartPins(clkPin, dioPin);
  if (tmWriteBytePins(clkPin, dioPin, 0x40)) {
    ackMask |= (1 << ackIndex);
  }
  ackIndex++;
  tmStopPins(clkPin, dioPin);

  tmStartPins(clkPin, dioPin);
  if (tmWriteBytePins(clkPin, dioPin, 0xC0)) {
    ackMask |= (1 << ackIndex);
  }
  ackIndex++;
  for (byte i = 0; i < 4; i++) {
    if (tmWriteBytePins(clkPin, dioPin, segments[i])) {
      ackMask |= (1 << ackIndex);
    }
    ackIndex++;
  }
  tmStopPins(clkPin, dioPin);

  tmStartPins(clkPin, dioPin);
  if (tmWriteBytePins(clkPin, dioPin, 0x88 | (brightness & 0x07))) {
    ackMask |= (1 << ackIndex);
  }
  tmStopPins(clkPin, dioPin);

  return ackMask;
}

void tmDisplayRaw(const byte segments[4]) {
  tmDisplayRawPins(segments, DISPLAY_CLK_PIN, DISPLAY_DIO_PIN, DISPLAY_BRIGHTNESS);
}

void tmClear() {
  const byte blank[4] = {SEG_BLANK, SEG_BLANK, SEG_BLANK, SEG_BLANK};
  tmDisplayRaw(blank);
}

byte segmentForChar(char c) {
  if (c >= 'a' && c <= 'z') {
    c = c - ('a' - 'A');
  }
  if (c >= '0' && c <= '9') {
    return SEG_DIGITS[c - '0'];
  }

  switch (c) {
    case '-': return SEG_DASH;
    case 'A': return 0x77;
    case 'B': return 0x7C;
    case 'C': return 0x39;
    case 'D': return 0x5E;
    case 'E': return 0x79;
    case 'F': return 0x71;
    case 'G': return 0x3D;
    case 'H': return 0x76;
    case 'I': return 0x06;
    case 'L': return 0x38;
    case 'N': return 0x54;
    case 'O': return 0x3F;
    case 'P': return 0x73;
    case 'R': return 0x50;
    case 'S': return 0x6D;
    case 'T': return 0x78;
    case 'U': return 0x3E;
    case 'Y': return 0x6E;
    default: return SEG_BLANK;
  }
}

void normalizeDisplayText(const char *text, char out[5]) {
  for (byte i = 0; i < 4; i++) {
    char c = text[i];
    if (c == '\0') {
      c = ' ';
    }
    if (c >= 'a' && c <= 'z') {
      c = c - ('a' - 'A');
    }
    out[i] = c;
  }
  out[4] = '\0';
}

void rememberDisplayText(const char *text, bool isDashes) {
  normalizeDisplayText(text, currentDisplayText);
  currentDisplayIsDashes = isDashes;
  lastClockRefreshMs = millis();
}

void showDisplayText(const char *text, bool isDashes) {
  rememberDisplayText(text, isDashes);

  byte segments[4];
  for (byte i = 0; i < 4; i++) {
    segments[i] = segmentForChar(currentDisplayText[i]);
  }
  tmDisplayRaw(segments);
}

void refreshCurrentDisplayIfDue(unsigned long now) {
  if (now - lastClockRefreshMs < DISPLAY_REFRESH_MS) {
    return;
  }

  lastClockRefreshMs = now;
}

void holdCurrentDisplayFor(unsigned long durationMs) {
  unsigned long startedAt = millis();
  while (millis() - startedAt < durationMs) {
    refreshCurrentDisplayIfDue(millis());
    delay(20);
  }
}

void displayText(const char *text) {
  showDisplayText(text, false);
  displayHoldUntilMs = millis() + DISPLAY_STATUS_HOLD_MS;
}

void displayDashes() {
  showDisplayText("----", true);
}

void displayInput() {
  char text[5] = "----";
  for (byte i = 0; i < inputLength && i < PASSWORD_LENGTH; i++) {
    text[i] = inputBuffer[i];
  }
  showDisplayText(text, false);
  displayHoldUntilMs = millis() + DISPLAY_STATUS_HOLD_MS;
}

void displayTime(const RtcTime &time, bool colonOn) {
  char text[5];
  text[0] = (char)('0' + ((time.hour / 10) % 10));
  text[1] = (char)('0' + (time.hour % 10));
  text[2] = (char)('0' + ((time.minute / 10) % 10));
  text[3] = (char)('0' + (time.minute % 10));
  text[4] = '\0';
  (void)colonOn;
  displayText(text);
}

void displayNoClock() {
  displayText("NOCL");
}

void displayNumber(unsigned int value) {
  char text[5] = "    ";
  if (value > 9999) {
    value = 9999;
  }

  text[3] = (char)('0' + (value % 10));
  value /= 10;
  if (value > 0) {
    text[2] = (char)('0' + (value % 10));
    value /= 10;
  }
  if (value > 0) {
    text[1] = (char)('0' + (value % 10));
    value /= 10;
  }
  if (value > 0) {
    text[0] = (char)('0' + (value % 10));
  }
  text[4] = '\0';
  displayText(text);
}

void flashText(const char *text, byte times, unsigned int onMs, unsigned int offMs) {
  char normalized[5];
  normalizeDisplayText(text, normalized);

  for (byte i = 0; i < times; i++) {
    showDisplayText(normalized, false);
    delay(onMs);
    tmClear();
    delay(offMs);
  }
  showDisplayText(normalized, false);
  displayHoldUntilMs = millis() + DISPLAY_STATUS_HOLD_MS;
}

byte bcdToDec(byte value) {
  return ((value >> 4) * 10) + (value & 0x0F);
}

byte decToBcd(byte value) {
  return ((value / 10) << 4) | (value % 10);
}

void rtcBeginTransaction() {
  digitalWrite(RTC_RST_PIN, LOW);
  digitalWrite(RTC_CLK_PIN, LOW);
  pinMode(RTC_DAT_PIN, OUTPUT);
  delayMicroseconds(4);
  digitalWrite(RTC_RST_PIN, HIGH);
  delayMicroseconds(4);
}

void rtcEndTransaction() {
  digitalWrite(RTC_RST_PIN, LOW);
  delayMicroseconds(4);
  pinMode(RTC_DAT_PIN, INPUT_PULLUP);
}

void rtcWriteByte(byte value) {
  pinMode(RTC_DAT_PIN, OUTPUT);
  for (byte i = 0; i < 8; i++) {
    digitalWrite(RTC_DAT_PIN, (value & 0x01) ? HIGH : LOW);
    delayMicroseconds(1);
    digitalWrite(RTC_CLK_PIN, HIGH);
    delayMicroseconds(1);
    digitalWrite(RTC_CLK_PIN, LOW);
    value >>= 1;
  }
}

byte rtcReadByte() {
  byte value = 0;
  pinMode(RTC_DAT_PIN, INPUT_PULLUP);
  for (byte i = 0; i < 8; i++) {
    if (digitalRead(RTC_DAT_PIN) == HIGH) {
      value |= (1 << i);
    }
    digitalWrite(RTC_CLK_PIN, HIGH);
    delayMicroseconds(1);
    digitalWrite(RTC_CLK_PIN, LOW);
    delayMicroseconds(1);
  }
  return value;
}

byte rtcReadRegister(byte command) {
  rtcBeginTransaction();
  rtcWriteByte(command);
  byte value = rtcReadByte();
  rtcEndTransaction();
  return value;
}

void rtcWriteRegister(byte command, byte value) {
  rtcBeginTransaction();
  rtcWriteByte(command);
  rtcWriteByte(value);
  rtcEndTransaction();
}

void rtcInitPins() {
  pinMode(RTC_RST_PIN, OUTPUT);
  pinMode(RTC_CLK_PIN, OUTPUT);
  pinMode(RTC_DAT_PIN, INPUT_PULLUP);
  digitalWrite(RTC_RST_PIN, LOW);
  digitalWrite(RTC_CLK_PIN, LOW);
}

bool rtcReadTime(RtcTime &out) {
  byte rawSecond = rtcReadRegister(0x81);
  byte rawMinute = rtcReadRegister(0x83);
  byte rawHour = rtcReadRegister(0x85);
  byte rawDate = rtcReadRegister(0x87);
  byte rawMonth = rtcReadRegister(0x89);
  byte rawYear = rtcReadRegister(0x8D);

  out.second = bcdToDec(rawSecond & 0x7F);
  out.minute = bcdToDec(rawMinute & 0x7F);

  if (rawHour & 0x40) {
    out.hour = bcdToDec(rawHour & 0x1F);
    if (rawHour & 0x20) {
      if (out.hour < 12) out.hour += 12;
    } else if (out.hour == 12) {
      out.hour = 0;
    }
  } else {
    out.hour = bcdToDec(rawHour & 0x3F);
  }

  out.day = bcdToDec(rawDate & 0x3F);
  out.month = bcdToDec(rawMonth & 0x1F);
  out.year = bcdToDec(rawYear);

  if (out.hour > 23 || out.minute > 59 || out.second > 59 ||
      out.month < 1 || out.month > 12 || out.day < 1 || out.day > 31) {
    return false;
  }

  return true;
}

bool rtcSetTime(const RtcTime &time) {
  if (time.hour > 23 || time.minute > 59 || time.second > 59 ||
      time.month < 1 || time.month > 12 || time.day < 1 || time.day > 31) {
    return false;
  }

  rtcWriteRegister(0x8E, 0x00); // Disable write protect.
  rtcWriteRegister(0x80, decToBcd(time.second) & 0x7F);
  rtcWriteRegister(0x82, decToBcd(time.minute));
  rtcWriteRegister(0x84, decToBcd(time.hour));
  rtcWriteRegister(0x86, decToBcd(time.day));
  rtcWriteRegister(0x88, decToBcd(time.month));
  rtcWriteRegister(0x8A, decToBcd((byte)1));
  rtcWriteRegister(0x8C, decToBcd(time.year));
  rtcWriteRegister(0x8E, 0x80); // Re-enable write protect.
  return true;
}

bool parseTwoDigits(const char *text, byte &out) {
  if (text[0] < '0' || text[0] > '9' || text[1] < '0' || text[1] > '9') {
    return false;
  }
  out = (byte)((text[0] - '0') * 10 + (text[1] - '0'));
  return true;
}

bool parseRtcCommand(const char *command, RtcTime &out) {
  const char *p = strstr(command, "SET_TIME=");
  if (!p) {
    p = strstr(command, "TIME=");
  }
  if (!p) {
    return false;
  }

  p = strchr(p, '=');
  if (!p) {
    return false;
  }
  p++;

  // Accept "YYYY-MM-DD HH:MM:SS".
  if (strlen(p) >= 19 && p[4] == '-' && p[7] == '-' && p[10] == ' ' &&
      p[13] == ':' && p[16] == ':') {
    byte yearHigh = 0;
    byte yearLow = 0;
    if (!parseTwoDigits(p + 2, yearHigh) ||
        !parseTwoDigits(p + 5, out.month) ||
        !parseTwoDigits(p + 8, out.day) ||
        !parseTwoDigits(p + 11, out.hour) ||
        !parseTwoDigits(p + 14, out.minute) ||
        !parseTwoDigits(p + 17, out.second)) {
      return false;
    }
    out.year = yearHigh;
    (void)yearLow;
    return true;
  }

  // Accept "HH:MM" or "HH:MM:SS"; keep current date if RTC is readable.
  if (strlen(p) >= 5 && p[2] == ':') {
    RtcTime current;
    if (rtcReadTime(current)) {
      out = current;
    } else {
      out.day = 1;
      out.month = 1;
      out.year = 26;
    }

    if (!parseTwoDigits(p, out.hour) || !parseTwoDigits(p + 3, out.minute)) {
      return false;
    }
    out.second = 0;
    if (strlen(p) >= 8 && p[5] == ':') {
      if (!parseTwoDigits(p + 6, out.second)) {
        return false;
      }
    }
    return true;
  }

  return false;
}

void updateIdleClockDisplay() {
  unsigned long now = millis();

  if (mode != MODE_IDLE) {
    refreshCurrentDisplayIfDue(now);
    return;
  }

  if (now < displayHoldUntilMs) {
    refreshCurrentDisplayIfDue(now);
    return;
  }

  if (!currentDisplayIsDashes) {
    displayDashes();
    return;
  }

  refreshCurrentDisplayIfDue(now);
}

void clearInput() {
  inputLength = 0;
  for (byte i = 0; i <= PASSWORD_LENGTH; i++) {
    inputBuffer[i] = '\0';
  }
  displayInput();
}

bool isDigitKey(char key) {
  return key >= '0' && key <= '9';
}

void appendDigit(char key) {
  if (inputLength >= PASSWORD_LENGTH) {
    return;
  }

  inputBuffer[inputLength++] = key;
  inputBuffer[inputLength] = '\0';
  displayInput();
}

bool inputHasFourDigits() {
  return inputLength == PASSWORD_LENGTH;
}

bool inputMatchesPassword() {
  if (!inputHasFourDigits()) {
    return false;
  }

  for (byte i = 0; i < PASSWORD_LENGTH; i++) {
    if (inputBuffer[i] != currentPassword[i]) {
      return false;
    }
  }
  return true;
}

bool passwordIsValid(const char password[PASSWORD_LENGTH + 1]) {
  for (byte i = 0; i < PASSWORD_LENGTH; i++) {
    if (password[i] < '0' || password[i] > '9') {
      return false;
    }
  }
  return true;
}

void saveCurrentPassword() {
  for (byte i = 0; i < PASSWORD_LENGTH; i++) {
    EEPROM.update(EEPROM_PASSWORD_ADDR + i, currentPassword[i]);
  }
  EEPROM.update(EEPROM_MARKER_ADDR, EEPROM_MARKER);
}

void setDefaultPassword() {
  currentPassword[0] = '1';
  currentPassword[1] = '2';
  currentPassword[2] = '3';
  currentPassword[3] = '4';
  currentPassword[4] = '\0';
  saveCurrentPassword();
}

void loadPassword() {
  if (EEPROM.read(EEPROM_MARKER_ADDR) != EEPROM_MARKER) {
    setDefaultPassword();
    return;
  }

  for (byte i = 0; i < PASSWORD_LENGTH; i++) {
    currentPassword[i] = EEPROM.read(EEPROM_PASSWORD_ADDR + i);
  }
  currentPassword[PASSWORD_LENGTH] = '\0';

  if (!passwordIsValid(currentPassword)) {
    setDefaultPassword();
  }
}

void replacePasswordWithInput() {
  for (byte i = 0; i < PASSWORD_LENGTH; i++) {
    currentPassword[i] = inputBuffer[i];
  }
  currentPassword[PASSWORD_LENGTH] = '\0';
  saveCurrentPassword();
}

void loadAuthorizedCards() {
  authorizedCount = 0;

  if (EEPROM.read(RFID_EEPROM_MAGIC_ADDR) != RFID_EEPROM_MAGIC ||
      EEPROM.read(RFID_EEPROM_VERSION_ADDR) != RFID_EEPROM_VERSION) {
    saveAuthorizedCards();
    return;
  }

  byte savedCount = EEPROM.read(RFID_EEPROM_COUNT_ADDR);
  if (savedCount > RFID_MAX_AUTH_CARDS) {
    savedCount = RFID_MAX_AUTH_CARDS;
  }

  for (byte slot = 0; slot < savedCount; slot++) {
    int base = RFID_EEPROM_RECORD_START + slot * RFID_EEPROM_RECORD_SIZE;
    byte uidSize = EEPROM.read(base);
    if (uidSize == 0 || uidSize > RFID_MAX_UID_SIZE) {
      continue;
    }

    authorizedCards[authorizedCount].size = uidSize;
    for (byte i = 0; i < RFID_MAX_UID_SIZE; i++) {
      authorizedCards[authorizedCount].bytes[i] = EEPROM.read(base + 1 + i);
    }
    authorizedCount++;
  }
}

void saveAuthorizedCards() {
  EEPROM.update(RFID_EEPROM_MAGIC_ADDR, RFID_EEPROM_MAGIC);
  EEPROM.update(RFID_EEPROM_VERSION_ADDR, RFID_EEPROM_VERSION);
  EEPROM.update(RFID_EEPROM_COUNT_ADDR, authorizedCount);

  for (byte slot = 0; slot < RFID_MAX_AUTH_CARDS; slot++) {
    int base = RFID_EEPROM_RECORD_START + slot * RFID_EEPROM_RECORD_SIZE;
    if (slot < authorizedCount) {
      EEPROM.update(base, authorizedCards[slot].size);
      for (byte i = 0; i < RFID_MAX_UID_SIZE; i++) {
        EEPROM.update(base + 1 + i, authorizedCards[slot].bytes[i]);
      }
    } else {
      EEPROM.update(base, 0);
      for (byte i = 0; i < RFID_MAX_UID_SIZE; i++) {
        EEPROM.update(base + 1 + i, 0);
      }
    }
  }
}

bool uidEquals(const CardUid &a, const CardUid &b) {
  if (a.size != b.size) {
    return false;
  }
  for (byte i = 0; i < a.size; i++) {
    if (a.bytes[i] != b.bytes[i]) {
      return false;
    }
  }
  return true;
}

bool isAuthorized(const CardUid &uid) {
  for (byte i = 0; i < authorizedCount; i++) {
    if (uidEquals(uid, authorizedCards[i])) {
      return true;
    }
  }
  return false;
}

void printUidHex(const CardUid &uid) {
  for (byte i = 0; i < uid.size; i++) {
    if (uid.bytes[i] < 0x10) {
      Serial.print(F("0"));
    }
    Serial.print(uid.bytes[i], HEX);
    if (i + 1 < uid.size) {
      Serial.print(F(" "));
    }
  }
}

void listAuthorizedCards() {
  Serial.print(F("AUTHORIZED_COUNT="));
  Serial.println(authorizedCount);

  for (byte i = 0; i < authorizedCount; i++) {
    Serial.print(F("AUTHORIZED_SLOT_"));
    Serial.print(i + 1);
    Serial.print(F("="));
    printUidHex(authorizedCards[i]);
    Serial.println();
  }
}

void enrollCard(const CardUid &uid) {
  if (isAuthorized(uid)) {
    Serial.println(F("ENROLL_SKIPPED_ALREADY_AUTHORIZED"));
    displayText("CARD");
    return;
  }

  if (authorizedCount >= RFID_MAX_AUTH_CARDS) {
    Serial.println(F("ENROLL_FAILED_CARD_LIST_FULL"));
    displayText("FULL");
    return;
  }

  authorizedCards[authorizedCount] = uid;
  authorizedCount++;
  saveAuthorizedCards();

  Serial.print(F("ENROLL_OK_SLOT="));
  Serial.println(authorizedCount);
  displayText("SAVE");
  beepAccessGranted();
  listAuthorizedCards();
}

void clearAuthorizedCards() {
  authorizedCount = 0;
  saveAuthorizedCards();
  enrollNextCard = false;
  Serial.println(F("AUTHORIZED_CARDS_CLEARED"));
  displayText("CLr ");
}

bool readCard(CardUid &out) {
  if (!rfid.PICC_IsNewCardPresent()) {
    return false;
  }
  if (!rfid.PICC_ReadCardSerial()) {
    return false;
  }

  out.size = rfid.uid.size;
  if (out.size > RFID_MAX_UID_SIZE) {
    out.size = RFID_MAX_UID_SIZE;
  }

  for (byte i = 0; i < RFID_MAX_UID_SIZE; i++) {
    out.bytes[i] = 0;
  }
  for (byte i = 0; i < out.size; i++) {
    out.bytes[i] = rfid.uid.uidByte[i];
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  return true;
}

int clampServoAngle(int angle) {
  if (angle < 0) return 0;
  if (angle > 180) return 180;
  return angle;
}

int clampServoTravelFromClosed(int angle) {
  int safeAngle = clampServoAngle(angle);
  int minAngle = servoClosedAngle - MAX_SERVO_TRAVEL_DEGREES;
  int maxAngle = servoClosedAngle + MAX_SERVO_TRAVEL_DEGREES;
  if (minAngle < 0) minAngle = 0;
  if (maxAngle > 180) maxAngle = 180;
  if (safeAngle < minAngle) return minAngle;
  if (safeAngle > maxAngle) return maxAngle;
  return safeAngle;
}

void normalizeServoConfig() {
  servoClosedAngle = clampServoAngle(servoClosedAngle);
  servoOpenAngle = clampServoTravelFromClosed(servoOpenAngle);

  if (servoOpenAngle == servoClosedAngle) {
    if (servoClosedAngle >= MAX_SERVO_TRAVEL_DEGREES) {
      servoOpenAngle = servoClosedAngle - MAX_SERVO_TRAVEL_DEGREES;
    } else {
      servoOpenAngle = servoClosedAngle + MAX_SERVO_TRAVEL_DEGREES;
    }
    servoOpenAngle = clampServoAngle(servoOpenAngle);
  }
}

void saveServoConfig() {
  normalizeServoConfig();
  EEPROM.update(EEPROM_SERVO_MARKER_ADDR, EEPROM_SERVO_MARKER);
  EEPROM.update(EEPROM_SERVO_CLOSED_ADDR, (byte)servoClosedAngle);
  EEPROM.update(EEPROM_SERVO_OPEN_ADDR, (byte)servoOpenAngle);
}

void resetServoConfig() {
  servoClosedAngle = DEFAULT_SERVO_CLOSED_ANGLE;
  servoOpenAngle = DEFAULT_SERVO_OPEN_ANGLE;
  saveServoConfig();
}

void loadServoConfig() {
  if (EEPROM.read(EEPROM_SERVO_MARKER_ADDR) != EEPROM_SERVO_MARKER) {
    resetServoConfig();
    return;
  }

  servoClosedAngle = EEPROM.read(EEPROM_SERVO_CLOSED_ADDR);
  servoOpenAngle = EEPROM.read(EEPROM_SERVO_OPEN_ADDR);

  if (servoClosedAngle < 0 || servoClosedAngle > 180 ||
      servoOpenAngle < 0 || servoOpenAngle > 180) {
    resetServoConfig();
    return;
  }

  normalizeServoConfig();
  saveServoConfig();
}

void requestVoicePrompt(const char *promptName) {
  Serial.print(F("VOICE_PROMPT_PLACEHOLDER="));
  Serial.println(promptName);
}

void buzzerOn() {
  if (ACTIVE_BUZZER_PIN == NO_PIN) {
    return;
  }
  digitalWrite(ACTIVE_BUZZER_PIN, BUZZER_ACTIVE_LEVEL);
}

void buzzerOff() {
  if (ACTIVE_BUZZER_PIN == NO_PIN) {
    return;
  }
  digitalWrite(ACTIVE_BUZZER_PIN, BUZZER_IDLE_LEVEL);
}

void beepOnce(unsigned int onMs, unsigned int offMs) {
  buzzerOn();
  delay(onMs);
  buzzerOff();
  if (offMs > 0) {
    delay(offMs);
  }
}

void beepKey() {
  beepOnce(28, 0);
}

void beepAccessGranted() {
  beepOnce(90, 70);
  beepOnce(90, 0);
}

void beepAccessDenied() {
  beepOnce(360, 120);
  beepOnce(360, 0);
}

void beepCardDetected() {
  beepOnce(45, 45);
}

void testBuzzer() {
  if (ACTIVE_BUZZER_PIN == NO_PIN) {
    Serial.println(F("BUZZER_DISABLED"));
    return;
  }
  Serial.println(F("BUZZER_TEST"));
  beepKey();
  delay(180);
  beepAccessGranted();
  delay(250);
  beepAccessDenied();
}

unsigned int servoPulseForAngle(int angle) {
  int safeAngle = clampServoAngle(angle);
  long span = (long)SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US;
  return (unsigned int)(SERVO_MIN_PULSE_US + (span * safeAngle) / 180L);
}

unsigned int pca9685CountForPulse(unsigned int pulseUs) {
  unsigned long count = ((unsigned long)pulseUs * 4096UL) / (1000000UL / PCA9685_PWM_FREQ_HZ);
  if (count > 4095UL) {
    count = 4095UL;
  }
  return (unsigned int)count;
}

bool pca9685WriteRegister(byte reg, byte value) {
  bool ok = i2cWrite8(PCA9685_ADDRESS, reg, value);
  pca9685Ok = pca9685Ok && ok;
  return ok;
}

bool pca9685SetPwm(byte channel, unsigned int onCount, unsigned int offCount) {
  if (!pca9685Ok || channel > 15) {
    return false;
  }

  byte base = PCA9685_LED0_ON_L_REG + 4 * channel;
  Wire.beginTransmission(PCA9685_ADDRESS);
  Wire.write(base);
  Wire.write(onCount & 0xFF);
  Wire.write(onCount >> 8);
  Wire.write(offCount & 0xFF);
  Wire.write(offCount >> 8);
  pca9685Ok = (Wire.endTransmission() == 0);
  return pca9685Ok;
}

bool pca9685SetServoAngle(byte channel, int angle) {
  unsigned int pulseUs = servoPulseForAngle(angle);
  unsigned int offCount = pca9685CountForPulse(pulseUs);
  return pca9685SetPwm(channel, 0, offCount);
}

bool pca9685SetPwmFreq(unsigned int freqHz) {
  byte oldMode = 0;
  if (!i2cRead8(PCA9685_ADDRESS, PCA9685_MODE1_REG, oldMode)) {
    pca9685Ok = false;
    return false;
  }

  float prescaleValue = ((float)PCA9685_OSCILLATOR_HZ / (4096.0f * (float)freqHz)) - 1.0f;
  byte prescale = (byte)(prescaleValue + 0.5f);
  byte sleepMode = (oldMode & ~PCA9685_MODE1_RESTART) | PCA9685_MODE1_SLEEP;

  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_MODE1_REG, sleepMode)) {
    pca9685Ok = false;
    return false;
  }
  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_PRESCALE_REG, prescale)) {
    pca9685Ok = false;
    return false;
  }
  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_MODE1_REG, oldMode)) {
    pca9685Ok = false;
    return false;
  }

  delay(5);
  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_MODE1_REG, oldMode | PCA9685_MODE1_RESTART | PCA9685_MODE1_AI)) {
    pca9685Ok = false;
    return false;
  }

  pca9685Ok = true;
  return true;
}

bool pca9685Begin() {
  pca9685Ok = i2cDevicePresent(PCA9685_ADDRESS);
  if (!pca9685Ok) {
    return false;
  }

  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_MODE1_REG, PCA9685_MODE1_AI)) {
    pca9685Ok = false;
    return false;
  }
  if (!i2cWrite8(PCA9685_ADDRESS, PCA9685_MODE2_REG, PCA9685_MODE2_OUTDRV)) {
    pca9685Ok = false;
    return false;
  }

  return pca9685SetPwmFreq(PCA9685_PWM_FREQ_HZ);
}

void sendServoPulse(int angle) {
  int safeAngle = clampServoAngle(angle);
  int pulseWidth = servoPulseForAngle(safeAngle);
  if (SERVO_PIN == NO_PIN) {
    return;
  }
  digitalWrite(SERVO_PIN, HIGH);
  delayMicroseconds(pulseWidth);
  digitalWrite(SERVO_PIN, LOW);
  delayMicroseconds(20000 - pulseWidth);
}

void sendServoPulses(int angle, unsigned int count) {
  if (SERVO_USE_PCA9685) {
    pca9685SetServoAngle(PCA9685_SERVO_CHANNEL, angle);
    return;
  }

  for (unsigned int i = 0; i < count; i++) {
    sendServoPulse(angle);
    refreshCurrentDisplayIfDue(millis());
  }
}

void holdServoAngle(int angle, unsigned long holdMs) {
  if (SERVO_USE_PCA9685) {
    pca9685SetServoAngle(PCA9685_SERVO_CHANNEL, angle);
    delay(holdMs);
    return;
  }

  unsigned long startMs = millis();
  do {
    sendServoPulse(angle);
    refreshCurrentDisplayIfDue(millis());
  } while (millis() - startMs < holdMs);
}

void moveServoToAngle(int angle, const char *reason) {
  int safeAngle = clampServoAngle(angle);
  Serial.print(F("SERVO_MOVE angle="));
  Serial.print(safeAngle);
  Serial.print(F(" reason="));
  Serial.println(reason);
  if (SERVO_USE_PCA9685) {
    if (pca9685SetServoAngle(PCA9685_SERVO_CHANNEL, safeAngle)) {
      Serial.print(F("SERVO_PWM=PCA9685 addr=0x"));
      Serial.print(PCA9685_ADDRESS, HEX);
      Serial.print(F(" channel="));
      Serial.println(PCA9685_SERVO_CHANNEL);
    } else {
      Serial.println(F("SERVO_PWM_ERROR=PCA9685_NOT_RESPONDING"));
    }
  } else {
    sendServoPulses(safeAngle, 45);
  }
}

void testDisplay() {
  Serial.println(F("DISPLAY_TEST"));
  Serial.println(F("DISPLAY_BACKEND=TM1637"));
  Serial.println(F("DISPLAY_PINS TM1637 CLK=D4 DIO=D3 VCC=5V GND=GND"));
  const byte allOn[4] = {SEG_ALL, SEG_ALL, SEG_ALL, SEG_ALL};
  tmDisplayRaw(allOn);
  delay(1200);
  tmClear();
  delay(250);
  displayText("8888");
  delay(800);
  tmClear();
  delay(250);
  displayText("OPEN");
  delay(800);
  displayText("CARD");
  delay(800);
  displayDashes();
}

void testDisplayHold() {
  Serial.println(F("DISPLAY_HOLD_TEST"));
  Serial.println(F("Each pattern holds for 5 seconds: ALL, 8888, OPEN, CARD."));
  Serial.println(F("DISPLAY_BACKEND=TM1637"));
  Serial.println(F("DISPLAY_PINS TM1637 CLK=D4 DIO=D3 VCC=5V GND=GND"));

  const byte allOn[4] = {SEG_ALL, SEG_ALL, SEG_ALL, SEG_ALL};
  tmDisplayRaw(allOn);
  holdCurrentDisplayFor(5000);
  displayText("8888");
  holdCurrentDisplayFor(5000);
  displayText("OPEN");
  holdCurrentDisplayFor(5000);
  displayText("CARD");
  displayHoldUntilMs = millis() + 5000;
}

void testTm1637Pins(const __FlashStringHelper *label, byte clkPin, byte dioPin) {
  Serial.print(F("TM1637_PROBE label="));
  Serial.print(label);
  Serial.print(F(" clk_pin="));
  Serial.print(clkPin);
  Serial.print(F(" dio_pin="));
  Serial.println(dioPin);

  tmReleaseHigh(clkPin);
  tmReleaseHigh(dioPin);
  delay(20);

  tmReleaseHigh(dioPin);
  delay(2);
  Serial.print(F("TM1637_DIO_IDLE_READ="));
  Serial.println(digitalRead(dioPin) == HIGH ? F("HIGH") : F("LOW"));
  tmReleaseHigh(dioPin);

  const byte allOn[4] = {SEG_ALL, SEG_ALL, SEG_ALL, SEG_ALL};
  byte ackMask = tmDisplayRawPins(allOn, clkPin, dioPin, 7);
  Serial.print(F("TM1637_ACK_MASK=0x"));
  if (ackMask < 0x10) {
    Serial.print('0');
  }
  Serial.print(ackMask, HEX);
  Serial.print(F(" expected=0x7F ack_all="));
  Serial.println(ackMask == 0x7F ? F("YES") : F("NO"));
  delay(2500);
}

void testTm1637Probe() {
  Serial.println(F("TM1637_PROBE_BEGIN"));
  Serial.println(F("Normal wiring should answer on CLK=D4 DIO=D3. The swapped probe checks accidental CLK/DIO reversal."));
  testTm1637Pins(F("NORMAL_D4_D3"), DISPLAY_CLK_PIN, DISPLAY_DIO_PIN);
  testTm1637Pins(F("SWAPPED_D3_D4"), DISPLAY_DIO_PIN, DISPLAY_CLK_PIN);

  tmReleaseHigh(DISPLAY_CLK_PIN);
  tmReleaseHigh(DISPLAY_DIO_PIN);
  displayDashes();
  Serial.println(F("TM1637_PROBE_END"));
}

void displayBootSelfTest() {
  const byte allOn[4] = {SEG_ALL, SEG_ALL, SEG_ALL, SEG_ALL};
  tmDisplayRaw(allOn);
  delay(250);
  displayText("BOOT");
  delay(250);
  displayDashes();
}

void closeDoorNow() {
  moveServoToAngle(servoClosedAngle, "close");
  doorOpen = false;
  displayText("CLOS");
  delay(SERVO_MOVE_MS);
}

const char* accessSystemModeName() {
  return accessSystemMode == ACCESS_MODE_HOME ? "HOME" : "SAFE";
}

void setAccessSystemMode(AccessSystemMode newMode, const char *sourceName) {
  accessSystemMode = newMode;
  Serial.print(F("ACCESS_SYSTEM_MODE="));
  Serial.print(accessSystemModeName());
  Serial.print(F(" source="));
  Serial.println(sourceName);

  if (newMode == ACCESS_MODE_SAFE) {
    if (doorOpen) {
      closeDoorNow();
    }
    displayText("SAFE");
  } else {
    displayText("HOME");
  }
}

void openDoorCycle(const char *sourceName) {
  Serial.print(F("DOOR_OPENING source="));
  Serial.println(sourceName);
  requestVoicePrompt("open");

  servoOpenAngle = clampServoTravelFromClosed(servoOpenAngle);
  moveServoToAngle(servoOpenAngle, "open");
  doorOpen = true;
  displayText("OPEN");

  holdServoAngle(servoOpenAngle, DOOR_HOLD_MS);

  Serial.println(F("DOOR_CLOSING"));
  requestVoicePrompt("close");
  closeDoorNow();
}

void grantAccess(const char *sourceName, const char *displayCode) {
  Serial.print(F("ACCESS_GRANTED source="));
  Serial.println(sourceName);
  beepAccessGranted();
  displayText(displayCode);
  delay(350);
  flashText("OPEN", 2, 120, 80);
  openDoorCycle(sourceName);
}

void denyAccess(const char *sourceName) {
  Serial.print(F("ACCESS_DENIED source="));
  Serial.println(sourceName);
  requestVoicePrompt("deny");
  beepAccessDenied();
  flashText("DENY", 3, 280, 180);
}

void printReaderInfo() {
  if (!RFID_ENABLED) {
    Serial.println(F("RFID_DISABLED"));
    return;
  }

  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  Serial.print(F("MFRC522_VERSION=0x"));
  if (version < 0x10) {
    Serial.print(F("0"));
  }
  Serial.println(version, HEX);
  if (version == 0x00 || version == 0xFF) {
    Serial.println(F("WARNING: RC522 not detected. Check 3.3V/GND/SPI/SS/RST-to-3.3V."));
  }
}

void printRtcStatus() {
  RtcTime time;
  if (rtcReadTime(time)) {
    rtcOk = true;
    lastRtcTime = time;
    Serial.print(F("rtc=OK time=20"));
    if (time.year < 10) Serial.print(F("0"));
    Serial.print(time.year);
    Serial.print(F("-"));
    if (time.month < 10) Serial.print(F("0"));
    Serial.print(time.month);
    Serial.print(F("-"));
    if (time.day < 10) Serial.print(F("0"));
    Serial.print(time.day);
    Serial.print(F(" "));
    if (time.hour < 10) Serial.print(F("0"));
    Serial.print(time.hour);
    Serial.print(F(":"));
    if (time.minute < 10) Serial.print(F("0"));
    Serial.print(time.minute);
    Serial.print(F(":"));
    if (time.second < 10) Serial.print(F("0"));
    Serial.println(time.second);
  } else {
    rtcOk = false;
    Serial.println(F("rtc=ERROR"));
  }
}

void printStatus() {
  Serial.println(F(""));
  Serial.println(F("UNO_DOOR_ACCESS_STATUS"));
  Serial.print(F("door="));
  Serial.println(doorOpen ? F("OPEN") : F("CLOSED"));
  Serial.print(F("system_mode="));
  Serial.println(accessSystemModeName());
  Serial.println(accessSystemMode == ACCESS_MODE_HOME ? F("remote_open=ENABLED") : F("remote_open=DENIED_IN_SAFE"));
  Serial.print(F("mode="));
  Serial.println(mode);
  Serial.print(F("keypad="));
  Serial.println(keypadEnabled ? F("ON") : F("OFF"));
  Serial.print(F("keypad_backend="));
  Serial.println(KEYPAD_USE_PCF8574 ? F("PCF8574_I2C") : F("UNO_DIRECT"));
  Serial.print(F("pcf8574=0x"));
  Serial.print(PCF8574_ADDRESS, HEX);
  Serial.print(F(" "));
  Serial.println(pcf8574Ok ? F("OK") : F("NOT_FOUND"));
  Serial.println(F("display_backend=TM1637 pins CLK=D4 DIO=D3"));
  Serial.print(F("servo_backend="));
  Serial.println(SERVO_USE_PCA9685 ? F("PCA9685_I2C") : F("UNO_DIRECT"));
  if (SERVO_USE_PCA9685) {
    Serial.print(F("pca9685=0x"));
    Serial.print(PCA9685_ADDRESS, HEX);
    Serial.print(F(" "));
    Serial.println(pca9685Ok ? F("OK") : F("NOT_FOUND"));
    Serial.print(F("servo_channel="));
    Serial.println(PCA9685_SERVO_CHANNEL);
  } else {
    Serial.print(F("servo_pin=D"));
    Serial.println(SERVO_PIN);
    Serial.println(F("pca9685=DISABLED"));
  }
  Serial.println(F("implemented=PIN keypad + RFID + TM1637 + direct D2 servo + buzzer + face trigger button"));
  Serial.println(F("rfid=enabled; RC522 RST should be tied to 3.3V"));
  Serial.println(F("rtc=disabled; DS1302 sacrificed for RFID pin budget"));
  Serial.println(F("bio=USB Serial placeholder: FACE_OK / ACCESS.GRANT"));
  Serial.println(F("isolation=serial, RFID, keypad, display and face trigger button are handled independently in loop"));
  Serial.println(F("buzzer=A2 active"));
  Serial.print(F("face_button="));
  Serial.println(pinIsActive(FACE_TRIGGER_BUTTON_PIN, FACE_BUTTON_ACTIVE_LEVEL) ? F("ACTIVE") : F("IDLE"));
  Serial.print(F("pir="));
  Serial.println(PIR_SENSOR_PIN == NO_PIN ? F("DISABLED") : (pinIsActive(PIR_SENSOR_PIN, PIR_ACTIVE_LEVEL) ? F("ACTIVE") : F("IDLE")));
  Serial.print(F("servo_open_angle="));
  Serial.println(servoOpenAngle);
  Serial.print(F("servo_closed_angle="));
  Serial.println(servoClosedAngle);
  Serial.print(F("servo_max_travel="));
  Serial.println(MAX_SERVO_TRAVEL_DEGREES);
  Serial.print(F("authorized_cards_saved="));
  Serial.println(authorizedCount);
  Serial.println(F("pins=servo D2; I2C A4/A5: PCF8574 keypad 0x20; TM1637 CLK D4 DIO D3; face button D8; PIR disabled; RC522 SS D10 MOSI D11 MISO D12 SCK D13 RST 3.3V; buzzer A2"));
  Serial.println(F(""));
}

void scanI2cBus() {
  Serial.println(F("I2C_SCAN_BEGIN"));
  byte found = 0;
  for (byte address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      Serial.print(F("I2C_DEVICE=0x"));
      if (address < 0x10) {
        Serial.print(F("0"));
      }
      Serial.println(address, HEX);
      found++;
    }
  }
  Serial.print(F("I2C_SCAN_FOUND="));
  Serial.println(found);
  Serial.println(F("I2C_SCAN_END"));
}

void testI2cDevices() {
  pcf8574Ok = i2cDevicePresent(PCF8574_ADDRESS);
  if (pcf8574Ok) {
    pcf8574ReleaseAll();
  }
  if (SERVO_USE_PCA9685) {
    pca9685Ok = i2cDevicePresent(PCA9685_ADDRESS);
    if (pca9685Ok) {
      pca9685Begin();
    }
  } else {
    pca9685Ok = false;
  }

  Serial.println(F("I2C_STATUS"));
  Serial.print(F("bus=SDA A4 SCL A5"));
  Serial.println();
  Serial.print(F("PCF8574 addr=0x"));
  Serial.print(PCF8574_ADDRESS, HEX);
  Serial.print(F(" status="));
  Serial.println(pcf8574Ok ? F("OK") : F("NOT_FOUND"));
  Serial.println(F("TM1637 status=NON_I2C pins CLK=D4 DIO=D3"));
  Serial.print(F("PCA9685 addr=0x"));
  Serial.print(PCA9685_ADDRESS, HEX);
  Serial.print(F(" status="));
  Serial.println(SERVO_USE_PCA9685 ? (pca9685Ok ? F("OK") : F("NOT_FOUND")) : F("DISABLED"));
}

void testKeypadScanner() {
  Serial.println(F("KEYPAD_TEST_BEGIN duration_ms=10000"));
  Serial.println(F("Press one key at a time. Expected default PIN test: *, 1, 2, 3, 4, #."));

  unsigned long startedAt = millis();
  byte lastLineA = 0;
  byte lastLineB = 0;
  char lastReportedKey = 0;
  unsigned long lastReportAt = 0;

  while (millis() - startedAt < 10000UL) {
    byte lineA = 0;
    byte lineB = 0;
    if (detectPressedPair(lineA, lineB)) {
      char key = keyForPair(lineA, lineB);
      unsigned long now = millis();
      if (lineA != lastLineA || lineB != lastLineB || key != lastReportedKey || now - lastReportAt > 450) {
        Serial.print(F("KEYPAD_PAIR lineA="));
        Serial.print(lineA);
        Serial.print(F(" lineB="));
        Serial.print(lineB);
        Serial.print(F(" key="));
        if (key) {
          Serial.println(key);
        } else {
          Serial.println(F("UNKNOWN"));
        }
        lastLineA = lineA;
        lastLineB = lineB;
        lastReportedKey = key;
        lastReportAt = now;
      }
    } else if (lastLineA != 0 || lastLineB != 0 || lastReportedKey != 0) {
      Serial.println(F("KEYPAD_RELEASED"));
      lastLineA = 0;
      lastLineB = 0;
      lastReportedKey = 0;
      lastReportAt = millis();
    }

    delay(25);
  }

  releaseAllKeyLines();
  Serial.println(F("KEYPAD_TEST_END"));
}

void printBinary8(byte value) {
  for (int bit = 7; bit >= 0; bit--) {
    Serial.print((value & (1 << bit)) ? '1' : '0');
  }
}

void testPcf8574Raw() {
  Serial.println(F("PCF8574_RAW_TEST_BEGIN duration_ms=10000"));
  Serial.println(F("Step 1: all PCF8574 pins released HIGH. Press keypad keys and watch raw value change."));
  Serial.println(F("Step 2: after 10 seconds, the sketch drives P0-P7 LOW one by one and prints raw reads."));

  pcf8574ReleaseAll();
  unsigned long startedAt = millis();
  byte lastValue = 0xFF;
  bool first = true;

  while (millis() - startedAt < 10000UL) {
    byte value = 0xFF;
    if (pcf8574Read(value)) {
      if (first || value != lastValue) {
        Serial.print(F("PCF8574_RAW released=0x"));
        if (value < 0x10) Serial.print(F("0"));
        Serial.print(value, HEX);
        Serial.print(F(" bits="));
        printBinary8(value);
        Serial.println();
        lastValue = value;
        first = false;
      }
    } else {
      Serial.println(F("PCF8574_RAW_READ_FAILED"));
      break;
    }
    delay(60);
  }

  Serial.println(F("PCF8574_DRIVE_SCAN_BEGIN"));
  for (byte drive = 0; drive < KEY_LINE_COUNT; drive++) {
    byte driveMask = 0xFF & ~(1 << keyExpanderBits[drive]);
    if (!pcf8574Write(driveMask)) {
      Serial.print(F("PCF8574_DRIVE_FAILED P"));
      Serial.println(keyExpanderBits[drive]);
      continue;
    }
    delayMicroseconds(120);
    byte value = 0xFF;
    if (pcf8574Read(value)) {
      Serial.print(F("DRIVE_LOW P"));
      Serial.print(keyExpanderBits[drive]);
      Serial.print(F(" raw=0x"));
      if (value < 0x10) Serial.print(F("0"));
      Serial.print(value, HEX);
      Serial.print(F(" bits="));
      printBinary8(value);
      Serial.println();
    } else {
      Serial.print(F("DRIVE_LOW P"));
      Serial.print(keyExpanderBits[drive]);
      Serial.println(F(" read=FAILED"));
    }
  }
  pcf8574ReleaseAll();
  Serial.println(F("PCF8574_RAW_TEST_END"));
}

void returnToIdle() {
  mode = MODE_IDLE;
  inputLength = 0;
  inputBuffer[0] = '\0';
  if (millis() >= displayHoldUntilMs) {
    displayHoldUntilMs = millis() + DISPLAY_STATUS_HOLD_MS;
  }
  Serial.println(F("Idle. Display will return to ready dashes. Press * for PIN, C to change PIN, # for STATUS."));
}

void confirmInput() {
  if (!inputHasFourDigits()) {
    denyAccess("PIN_SHORT");
    returnToIdle();
    return;
  }

  if (mode == MODE_UNLOCK_INPUT) {
    if (inputMatchesPassword()) {
      grantAccess("PIN", "PIN ");
    } else {
      denyAccess("PIN");
    }
    returnToIdle();
    return;
  }

  if (mode == MODE_CHANGE_OLD_INPUT) {
    if (inputMatchesPassword()) {
      Serial.println(F("Old PIN accepted. Press * and enter new PIN."));
      displayText("nEU ");
      mode = MODE_CHANGE_NEW_WAIT;
    } else {
      Serial.println(F("Old PIN wrong."));
      denyAccess("PIN_CHANGE");
      returnToIdle();
    }
    return;
  }

  if (mode == MODE_CHANGE_NEW_INPUT) {
    replacePasswordWithInput();
    Serial.println(F("PIN changed."));
    flashText("SAVE", 3, 180, 140);
    returnToIdle();
  }
}

void handleKey(char key) {
  Serial.print(F("Key: "));
  Serial.println(key);
  beepKey();

  if (key == 'D') {
    returnToIdle();
    return;
  }

  if (mode == MODE_IDLE) {
    if (key == '*') {
      mode = MODE_UNLOCK_INPUT;
      displayText("PIN ");
      delay(250);
      clearInput();
    } else if (key == 'C') {
      mode = MODE_CHANGE_OLD_WAIT;
      displayText("OLD ");
      Serial.println(F("Change mode. Press * and enter old PIN."));
    } else if (key == '#') {
      printStatus();
      displayText("StAt");
    }
    return;
  }

  if (mode == MODE_CHANGE_OLD_WAIT) {
    if (key == '*') {
      mode = MODE_CHANGE_OLD_INPUT;
      clearInput();
    }
    return;
  }

  if (mode == MODE_CHANGE_NEW_WAIT) {
    if (key == '*') {
      mode = MODE_CHANGE_NEW_INPUT;
      clearInput();
    }
    return;
  }

  if (key == '*') {
    clearInput();
    return;
  }

  if (key == '#') {
    confirmInput();
    return;
  }

  if (isDigitKey(key)) {
    appendDigit(key);
  }
}

void handleRfid() {
  if (!RFID_ENABLED) {
    return;
  }

  if (millis() - lastCardReadMs < RFID_SCAN_GAP_MS) {
    return;
  }

  if (enrollNextCard && millis() > enrollDeadlineMs) {
    enrollNextCard = false;
    Serial.println(F("ENROLL_TIMEOUT"));
    displayText("tout");
  }

  CardUid scanned;
  if (!readCard(scanned)) {
    return;
  }
  lastCardReadMs = millis();
  beepCardDetected();

  Serial.print(F("CARD_UID_HEX="));
  printUidHex(scanned);
  Serial.println();

  if (enrollNextCard) {
    enrollNextCard = false;
    enrollCard(scanned);
    return;
  }

  if (isAuthorized(scanned)) {
    grantAccess("RFID", "CARD");
  } else {
    Serial.println(F("RFID_DENIED"));
    denyAccess("RFID");
  }

  returnToIdle();
}

void testRfidReader() {
  Serial.println(F("RFID_TEST"));
  printReaderInfo();
  Serial.println(F("Scan a card now. Any readable card should print CARD_UID_HEX and give one short beep."));
  displayText("RFID");
  beepCardDetected();
}

bool pinIsActive(byte pin, byte activeLevel) {
  if (pin == NO_PIN) {
    return false;
  }
  return digitalRead(pin) == activeLevel;
}

void triggerFaceRecognitionButton() {
  Serial.println(F("FACE_TRIGGER_BUTTON"));
  Serial.println(F("FACE_TRIGGER=BUTTON"));
}

void handleFaceTriggerButton() {
  bool active = pinIsActive(FACE_TRIGGER_BUTTON_PIN, FACE_BUTTON_ACTIVE_LEVEL);
  unsigned long now = millis();

  if (active && !lastFaceButtonState && now - lastFaceButtonAt >= FACE_BUTTON_DEBOUNCE_MS) {
    lastFaceButtonAt = now;
    triggerFaceRecognitionButton();
  }

  lastFaceButtonState = active;
}

void handlePirSensor() {
  // PIR detection is intentionally disabled in the current door-access design.
}

void uppercaseInPlace(char *text) {
  for (byte i = 0; text[i] != '\0'; i++) {
    if (text[i] >= 'a' && text[i] <= 'z') {
      text[i] = text[i] - ('a' - 'A');
    }
  }
}

bool containsToken(const char *text, const char *token) {
  return strstr(text, token) != NULL;
}

bool parseAngleAfter(const char *command, const char *token, int &angleOut) {
  const char *position = strstr(command, token);
  if (!position) {
    return false;
  }

  position += strlen(token);
  while (*position == ' ' || *position == '=' || *position == ':' || *position == '_') {
    position++;
  }

  if (*position < '0' || *position > '9') {
    return false;
  }

  angleOut = clampServoAngle(atoi(position));
  return true;
}

void testServoCycle() {
  Serial.println(F("SERVO_TEST_BEGIN"));
  displayText("tESt");
  delay(300);
  moveServoToAngle(servoOpenAngle, "test_open");
  holdServoAngle(servoOpenAngle, 1000);
  moveServoToAngle(servoClosedAngle, "test_close");
  doorOpen = false;
  Serial.println(F("SERVO_TEST_END"));
}

void processSerialCommand(char *command) {
  uppercaseInPlace(command);

  if (command[0] == '\0') {
    return;
  }

  Serial.print(F("SERIAL_COMMAND="));
  Serial.println(command);

  if (containsToken(command, "SET_TIME") || containsToken(command, "TIME=")) {
    Serial.println(F("RTC_DISABLED: DS1302 was removed so RFID can use D10-D13."));
    displayNoClock();
    returnToIdle();
    return;
  }

  if (containsToken(command, "STATUS") || containsToken(command, "HELP")) {
    printStatus();
    Serial.println(F("RFID commands: ENROLL_CARD, LIST_CARDS, CLEAR_CARDS"));
    Serial.println(F("Mode commands: MODE_HOME, MODE_SAFE; OPEN is accepted only in HOME mode"));
    Serial.println(F("Door commands: OPEN, CLOSE, SERVO=90, SET_OPEN=0, SET_CLOSE=90"));
    Serial.println(F("Sensor commands: TEST_RFID, TEST_FACE_BUTTON, SENSOR_STATUS, TEST_I2C, SCAN_I2C, TEST_KEYPAD, TEST_PCF_RAW"));
    Serial.println(F("Display commands: TEST_DISPLAY, TEST_DISPLAY_HOLD, TEST_TM1637"));
    Serial.println(F("Isolation commands: KEYPAD_OFF, KEYPAD_ON"));
    Serial.println(F("Authorized grant commands: FACE_OK, ACCESS.GRANT"));
    return;
  }

  if (containsToken(command, "ENROLL_CARD") || strcmp(command, "E") == 0) {
    enrollNextCard = true;
    enrollDeadlineMs = millis() + RFID_ENROLL_TIMEOUT_MS;
    Serial.println(F("ENROLL_READY: scan one card within 30 seconds."));
    displayText("Enr ");
    return;
  }

  if (containsToken(command, "LIST_CARDS") || strcmp(command, "L") == 0) {
    listAuthorizedCards();
    displayText("LISt");
    returnToIdle();
    return;
  }

  if (containsToken(command, "CLEAR_CARDS")) {
    clearAuthorizedCards();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_RFID")) {
    testRfidReader();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_FACE_BUTTON") || containsToken(command, "TEST_DOORBELL")) {
    triggerFaceRecognitionButton();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_I2C") || containsToken(command, "I2C_STATUS")) {
    testI2cDevices();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_KEYPAD") || containsToken(command, "KEYPAD_TEST")) {
    testKeypadScanner();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_PCF_RAW") || containsToken(command, "PCF_RAW")) {
    testPcf8574Raw();
    returnToIdle();
    return;
  }

  if (containsToken(command, "SCAN_I2C") || containsToken(command, "I2C_SCAN")) {
    scanI2cBus();
    returnToIdle();
    return;
  }

  if (containsToken(command, "SENSOR_STATUS")) {
    Serial.print(F("face_button="));
    Serial.println(pinIsActive(FACE_TRIGGER_BUTTON_PIN, FACE_BUTTON_ACTIVE_LEVEL) ? F("ACTIVE") : F("IDLE"));
    Serial.print(F("pir="));
    Serial.println(PIR_SENSOR_PIN == NO_PIN ? F("DISABLED") : (pinIsActive(PIR_SENSOR_PIN, PIR_ACTIVE_LEVEL) ? F("ACTIVE") : F("IDLE")));
    return;
  }

  if (containsToken(command, "TEST_DISPLAY_HOLD") || containsToken(command, "DISPLAY_HOLD")) {
    testDisplayHold();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_TM1637") || containsToken(command, "TM1637_PROBE")) {
    testTm1637Probe();
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_DISPLAY")) {
    testDisplay();
    returnToIdle();
    return;
  }

  if (containsToken(command, "KEYPAD_OFF")) {
    keypadEnabled = false;
    releaseAllKeyLines();
    Serial.println(F("KEYPAD=OFF; serial, display, RFID, face trigger button and camera grant remain active."));
    returnToIdle();
    return;
  }

  if (containsToken(command, "KEYPAD_ON")) {
    keypadEnabled = true;
    releaseAllKeyLines();
    Serial.println(F("KEYPAD=ON"));
    returnToIdle();
    return;
  }

  if (containsToken(command, "TEST_BUZZER")) {
    testBuzzer();
    returnToIdle();
    return;
  }

  if (containsToken(command, "BUZZER_ON")) {
    buzzerOn();
    Serial.println(F("BUZZER_ON"));
    return;
  }

  if (containsToken(command, "BUZZER_OFF")) {
    buzzerOff();
    Serial.println(F("BUZZER_OFF"));
    return;
  }

  if (containsToken(command, "TEST_SERVO")) {
    testServoCycle();
    returnToIdle();
    return;
  }

  if (containsToken(command, "RESET_SERVO")) {
    resetServoConfig();
    Serial.println(F("SERVO_CONFIG_RESET"));
    printStatus();
    returnToIdle();
    return;
  }

  int parsedAngle = 0;
  if (parseAngleAfter(command, "SET_OPEN", parsedAngle)) {
    servoOpenAngle = parsedAngle;
    saveServoConfig();
    moveServoToAngle(servoOpenAngle, "set_open");
    Serial.println(F("SERVO_OPEN_SAVED"));
    returnToIdle();
    return;
  }

  if (parseAngleAfter(command, "SET_CLOSE", parsedAngle)) {
    servoClosedAngle = parsedAngle;
    saveServoConfig();
    moveServoToAngle(servoClosedAngle, "set_close");
    Serial.println(F("SERVO_CLOSE_SAVED"));
    returnToIdle();
    return;
  }

  if (parseAngleAfter(command, "SERVO", parsedAngle) ||
      parseAngleAfter(command, "ANGLE", parsedAngle)) {
    moveServoToAngle(parsedAngle, "manual");
    returnToIdle();
    return;
  }

  if (strcmp(command, "HOME") == 0 ||
      containsToken(command, "MODE_HOME") ||
      containsToken(command, "HOME_MODE")) {
    setAccessSystemMode(ACCESS_MODE_HOME, "serial");
    returnToIdle();
    return;
  }

  if (strcmp(command, "SAFE") == 0 ||
      containsToken(command, "MODE_SAFE") ||
      containsToken(command, "SAFE_MODE")) {
    setAccessSystemMode(ACCESS_MODE_SAFE, "serial");
    returnToIdle();
    return;
  }

  if (containsToken(command, "CLOSE")) {
    closeDoorNow();
    returnToIdle();
    return;
  }

  if (containsToken(command, "PLAY_OPEN")) {
    requestVoicePrompt("open");
    return;
  }

  if (containsToken(command, "PLAY_DENY")) {
    requestVoicePrompt("deny");
    return;
  }

  bool directOpenCommand = strcmp(command, "OPEN") == 0 ||
                           containsToken(command, "REMOTE_OPEN") ||
                           containsToken(command, "DOOR_OPEN");
  if (directOpenCommand) {
    if (accessSystemMode == ACCESS_MODE_HOME) {
      grantAccess("REMOTE_HOME", "OPEN");
    } else {
      Serial.println(F("REMOTE_OPEN_DENIED mode=SAFE; use PIN, RFID, FACE_OK or ACCESS.GRANT."));
      denyAccess("REMOTE_SAFE");
    }
    returnToIdle();
    return;
  }

  if (containsToken(command, "FACE_DENY") ||
      containsToken(command, "FINGER_DENY") ||
      containsToken(command, "VOICEPRINT_DENY") ||
      containsToken(command, "ACCESS.DENY") ||
      containsToken(command, "DENY")) {
    if (containsToken(command, "FACE")) {
      denyAccess("FACE");
    } else if (containsToken(command, "FINGER")) {
      denyAccess("FINGER");
    } else if (containsToken(command, "VOICEPRINT")) {
      denyAccess("VOICEPRINT");
    } else {
      denyAccess("REMOTE");
    }
    returnToIdle();
    return;
  }

  if (containsToken(command, "FACE_OK")) {
    grantAccess("FACE", "FACE");
    returnToIdle();
    return;
  }

  if (containsToken(command, "FINGER_OK")) {
    grantAccess("FINGER", "FInG");
    returnToIdle();
    return;
  }

  if (containsToken(command, "VOICEPRINT_OK")) {
    grantAccess("VOICEPRINT", "VOIC");
    returnToIdle();
    return;
  }

  if (containsToken(command, "ACCESS.GRANT") ||
      containsToken(command, "AUTH_OK") ||
      containsToken(command, "GRANT")) {
    if (containsToken(command, "FACE")) {
      grantAccess("FACE", "FACE");
    } else if (containsToken(command, "FINGER")) {
      grantAccess("FINGER", "FInG");
    } else if (containsToken(command, "VOICEPRINT")) {
      grantAccess("VOICEPRINT", "VOIC");
    } else {
      grantAccess("REMOTE", "OPEN");
    }
    returnToIdle();
    return;
  }

  Serial.println(F("UNKNOWN_COMMAND. Send HELP for commands."));
}

void handleSerialInput() {
  while (Serial.available() > 0) {
    char ch = Serial.read();

    if (ch == '\r' || ch == '\n') {
      serialBuffer[serialLength] = '\0';
      processSerialCommand(serialBuffer);
      serialLength = 0;
      serialBuffer[0] = '\0';
      continue;
    }

    if (serialLength < SERIAL_BUFFER_SIZE - 1) {
      serialBuffer[serialLength++] = ch;
    } else {
      serialLength = 0;
      serialBuffer[0] = '\0';
      Serial.println(F("SERIAL_COMMAND_TOO_LONG"));
    }
  }
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  Wire.setClock(100000L);

  if (ACTIVE_BUZZER_PIN != NO_PIN) {
    pinMode(ACTIVE_BUZZER_PIN, OUTPUT);
    buzzerOff();
  }
  pinMode(FACE_TRIGGER_BUTTON_PIN, INPUT);
  if (PIR_SENSOR_PIN != NO_PIN) {
    pinMode(PIR_SENSOR_PIN, INPUT);
  }

  tmReleaseHigh(DISPLAY_CLK_PIN);
  tmReleaseHigh(DISPLAY_DIO_PIN);
  displayBootSelfTest();

  pcf8574Begin();
  if (SERVO_USE_PCA9685) {
    pca9685Begin();
  } else {
    pca9685Ok = false;
  }
  releaseAllKeyLines();

  if (!SERVO_USE_PCA9685 && SERVO_PIN != NO_PIN) {
    pinMode(SERVO_PIN, OUTPUT);
    digitalWrite(SERVO_PIN, LOW);
  }
  loadServoConfig();
  sendServoPulses(servoClosedAngle, 45);
  doorOpen = false;

  loadPassword();

  loadAuthorizedCards();
  if (RFID_ENABLED) {
    SPI.begin();
    rfid.PCD_Init();
    delay(80);
  }

  Serial.println(F(""));
  Serial.println(F("UNO door access PIN + RFID + I2C keypad + TM1637 + direct D2 servo ready. Default mode is SAFE; direct OPEN is HOME-only."));
  testI2cDevices();
  printReaderInfo();
  printStatus();
  returnToIdle();
}

void loop() {
  handleSerialInput();
  handleFaceTriggerButton();
  handleRfid();

  char key = readKeyOnce();
  if (key) {
    handleKey(key);
  }

  updateIdleClockDisplay();
}
