// 4x4 matrix keypad mapped read test.
//
// Current wiring:
//   Keypad wire 1 -> D3 S
//   Keypad wire 2 -> D4 S
//   Keypad wire 3 -> D5 S
//   Keypad wire 4 -> D6 S
//   Keypad wire 5 -> D7 S
//   Keypad wire 6 -> D8 S
//   Keypad wire 7 -> D9 S
//   Keypad wire 8 -> D10 S
//
// Open Serial Monitor at 9600 baud. Press one key at a time.
// This sketch does not need the external Keypad.h library.

const byte KEY_LINE_COUNT = 8;
const byte keyPins[KEY_LINE_COUNT] = {3, 4, 5, 6, 7, 8, 9, 10};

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

char lastKey = 0;
unsigned long lastPrintAt = 0;

void releaseAllLines() {
  for (byte i = 0; i < KEY_LINE_COUNT; i++) {
    pinMode(keyPins[i], INPUT_PULLUP);
  }
}

bool detectPressedPair(byte &lineA, byte &lineB) {
  releaseAllLines();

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
        releaseAllLines();
        return true;
      }
    }

    pinMode(keyPins[drive], INPUT_PULLUP);
  }

  releaseAllLines();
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

void setup() {
  Serial.begin(9600);
  releaseAllLines();
  Serial.println("4x4 keypad mapped read test");
  Serial.println("Press one key at a time.");
}

void loop() {
  byte lineA = 0;
  byte lineB = 0;

  if (!detectPressedPair(lineA, lineB)) {
    lastKey = 0;
    return;
  }

  char key = keyForPair(lineA, lineB);
  unsigned long now = millis();
  if (key == lastKey && now - lastPrintAt < 500) {
    return;
  }

  lastKey = key;
  lastPrintAt = now;

  Serial.print("Key: ");
  if (key) {
    Serial.print(key);
  } else {
    Serial.print("UNKNOWN");
  }
  Serial.print("  WIRE ");
  Serial.print(lineA);
  Serial.print(" <-> WIRE ");
  Serial.println(lineB);
}
