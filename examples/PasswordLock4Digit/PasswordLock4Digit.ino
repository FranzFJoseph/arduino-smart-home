// 4-digit numeric password lock with a 4x4 matrix keypad and TM1637 display.
//
// Circuit:
//   Keypad wire 1 -> D3 S
//   Keypad wire 2 -> D4 S
//   Keypad wire 3 -> D5 S
//   Keypad wire 4 -> D6 S
//   Keypad wire 5 -> D7 S
//   Keypad wire 6 -> D8 S
//   Keypad wire 7 -> D9 S
//   Keypad wire 8 -> D10 S
//
//   4-Digit Display CLK -> D11 S
//   4-Digit Display DIO -> D12 S
//   4-Digit Display VCC -> V / 5V
//   4-Digit Display GND -> G / GND
//
//   Reserved servo signal -> D2 S
//
// Usage:
//   * starts or clears password input.
//   # confirms the current 4-digit input.
//   C starts password change mode.
//   D cancels password change mode.
//   Default password is 1234. Changed password is saved in EEPROM.

#include <EEPROM.h>

const byte KEY_LINE_COUNT = 8;
const byte keyPins[KEY_LINE_COUNT] = {3, 4, 5, 6, 7, 8, 9, 10};

const byte DISPLAY_CLK_PIN = 11;
const byte DISPLAY_DIO_PIN = 12;
const byte RESERVED_SERVO_PIN = 2;

const byte DISPLAY_BRIGHTNESS = 5; // 0 to 7.

const int EEPROM_PASSWORD_ADDR = 0;
const int EEPROM_MARKER_ADDR = 10;
const byte EEPROM_MARKER = 0xA5;

const byte PASSWORD_LENGTH = 4;
char currentPassword[PASSWORD_LENGTH + 1] = "1234";
char inputBuffer[PASSWORD_LENGTH + 1] = "";
byte inputLength = 0;

enum LockMode {
  MODE_IDLE,
  MODE_UNLOCK_INPUT,
  MODE_CHANGE_OLD_WAIT,
  MODE_CHANGE_OLD_INPUT,
  MODE_CHANGE_NEW_WAIT,
  MODE_CHANGE_NEW_INPUT
};

LockMode mode = MODE_IDLE;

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

char lastPhysicalKey = 0;
unsigned long lastKeyAt = 0;

const byte SEG_BLANK = 0x00;
const byte SEG_DASH = 0x40;
const byte SEG_DIGITS[10] = {
  0x3F, // 0
  0x06, // 1
  0x5B, // 2
  0x4F, // 3
  0x66, // 4
  0x6D, // 5
  0x7D, // 6
  0x07, // 7
  0x7F, // 8
  0x6F  // 9
};

void releaseAllKeyLines() {
  for (byte i = 0; i < KEY_LINE_COUNT; i++) {
    pinMode(keyPins[i], INPUT_PULLUP);
  }
}

bool detectPressedPair(byte &lineA, byte &lineB) {
  releaseAllKeyLines();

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

char keyForPair(byte lineA, byte lineB) {
  for (byte i = 0; i < sizeof(KEY_MAP) / sizeof(KEY_MAP[0]); i++) {
    if (KEY_MAP[i].lineA == lineA && KEY_MAP[i].lineB == lineB) {
      return KEY_MAP[i].key;
    }
  }
  return 0;
}

char readKeyOnce() {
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
  delayMicroseconds(5);
}

void tmStart() {
  digitalWrite(DISPLAY_DIO_PIN, HIGH);
  digitalWrite(DISPLAY_CLK_PIN, HIGH);
  tmDelay();
  digitalWrite(DISPLAY_DIO_PIN, LOW);
  tmDelay();
  digitalWrite(DISPLAY_CLK_PIN, LOW);
}

void tmStop() {
  digitalWrite(DISPLAY_CLK_PIN, LOW);
  tmDelay();
  digitalWrite(DISPLAY_DIO_PIN, LOW);
  tmDelay();
  digitalWrite(DISPLAY_CLK_PIN, HIGH);
  tmDelay();
  digitalWrite(DISPLAY_DIO_PIN, HIGH);
  tmDelay();
}

void tmWriteByte(byte value) {
  for (byte i = 0; i < 8; i++) {
    digitalWrite(DISPLAY_CLK_PIN, LOW);
    digitalWrite(DISPLAY_DIO_PIN, (value & 0x01) ? HIGH : LOW);
    tmDelay();
    digitalWrite(DISPLAY_CLK_PIN, HIGH);
    tmDelay();
    value >>= 1;
  }

  digitalWrite(DISPLAY_CLK_PIN, LOW);
  pinMode(DISPLAY_DIO_PIN, INPUT_PULLUP);
  tmDelay();
  digitalWrite(DISPLAY_CLK_PIN, HIGH);
  tmDelay();
  digitalWrite(DISPLAY_CLK_PIN, LOW);
  pinMode(DISPLAY_DIO_PIN, OUTPUT);
}

void tmDisplayRaw(const byte segments[4]) {
  tmStart();
  tmWriteByte(0x40);
  tmStop();

  tmStart();
  tmWriteByte(0xC0);
  for (byte i = 0; i < 4; i++) {
    tmWriteByte(segments[i]);
  }
  tmStop();

  tmStart();
  tmWriteByte(0x88 | (DISPLAY_BRIGHTNESS & 0x07));
  tmStop();
}

byte segmentForChar(char c) {
  if (c >= '0' && c <= '9') {
    return SEG_DIGITS[c - '0'];
  }

  switch (c) {
    case '-': return SEG_DASH;
    case 'A': return 0x77;
    case 'C': return 0x39;
    case 'D': return 0x5E;
    case 'E': return 0x79;
    case 'F': return 0x71;
    case 'G': return 0x3D;
    case 'H': return 0x76;
    case 'L': return 0x38;
    case 'N':
    case 'n': return 0x54;
    case 'O':
    case 'o': return 0x3F;
    case 'P': return 0x73;
    case 'R':
    case 'r': return 0x50;
    case 'S': return 0x6D;
    case 'U': return 0x3E;
    default: return SEG_BLANK;
  }
}

void displayText(const char text[4]) {
  byte segments[4];
  for (byte i = 0; i < 4; i++) {
    segments[i] = segmentForChar(text[i]);
  }
  tmDisplayRaw(segments);
}

void displayDashes() {
  const byte segments[4] = {SEG_DASH, SEG_DASH, SEG_DASH, SEG_DASH};
  tmDisplayRaw(segments);
}

void displayInput() {
  byte segments[4] = {SEG_DASH, SEG_DASH, SEG_DASH, SEG_DASH};
  for (byte i = 0; i < inputLength && i < PASSWORD_LENGTH; i++) {
    segments[i] = segmentForChar(inputBuffer[i]);
  }
  tmDisplayRaw(segments);
}

void flashText(const char text[4], byte times, unsigned int onMs, unsigned int offMs) {
  const byte blank[4] = {SEG_BLANK, SEG_BLANK, SEG_BLANK, SEG_BLANK};
  byte segments[4];
  for (byte i = 0; i < 4; i++) {
    segments[i] = segmentForChar(text[i]);
  }

  for (byte i = 0; i < times; i++) {
    tmDisplayRaw(segments);
    delay(onMs);
    tmDisplayRaw(blank);
    delay(offMs);
  }
}

void showSuccess() {
  flashText("OPEN", 4, 140, 120);
}

void showError() {
  flashText("ERRO", 3, 380, 250);
}

void showSaved() {
  flashText("SAVE", 3, 180, 140);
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

void onPasswordAccepted() {
  Serial.println("Password accepted. Servo entry reserved on D2.");
  // Later servo code can be added here:
  //   attach servo to RESERVED_SERVO_PIN
  //   rotate to open angle
  //   wait
  //   rotate back to close angle
}

void returnToIdle() {
  mode = MODE_IDLE;
  inputLength = 0;
  inputBuffer[0] = '\0';
  displayDashes();
  Serial.println("Idle. Press * to enter password, C to change password.");
}

void confirmInput() {
  if (!inputHasFourDigits()) {
    showError();
    returnToIdle();
    return;
  }

  if (mode == MODE_UNLOCK_INPUT) {
    if (inputMatchesPassword()) {
      Serial.println("Password correct.");
      showSuccess();
      onPasswordAccepted();
    } else {
      Serial.println("Wrong password.");
      showError();
    }
    returnToIdle();
    return;
  }

  if (mode == MODE_CHANGE_OLD_INPUT) {
    if (inputMatchesPassword()) {
      Serial.println("Old password correct. Press * and enter new password.");
      displayText("nEU ");
      mode = MODE_CHANGE_NEW_WAIT;
    } else {
      Serial.println("Old password wrong.");
      showError();
      returnToIdle();
    }
    return;
  }

  if (mode == MODE_CHANGE_NEW_INPUT) {
    replacePasswordWithInput();
    Serial.println("Password changed.");
    showSaved();
    returnToIdle();
  }
}

void handleKey(char key) {
  Serial.print("Key: ");
  Serial.println(key);

  if (key == 'D' && mode != MODE_UNLOCK_INPUT) {
    returnToIdle();
    return;
  }

  if (mode == MODE_IDLE) {
    if (key == '*') {
      mode = MODE_UNLOCK_INPUT;
      clearInput();
    } else if (key == 'C') {
      mode = MODE_CHANGE_OLD_WAIT;
      displayText("OLD ");
      Serial.println("Change mode. Press * and enter old password.");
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

void setup() {
  Serial.begin(9600);

  pinMode(RESERVED_SERVO_PIN, OUTPUT);
  digitalWrite(RESERVED_SERVO_PIN, LOW);

  pinMode(DISPLAY_CLK_PIN, OUTPUT);
  pinMode(DISPLAY_DIO_PIN, OUTPUT);
  digitalWrite(DISPLAY_CLK_PIN, HIGH);
  digitalWrite(DISPLAY_DIO_PIN, HIGH);

  releaseAllKeyLines();
  loadPassword();
  returnToIdle();
}

void loop() {
  char key = readKeyOnce();
  if (key) {
    handleKey(key);
  }
}
