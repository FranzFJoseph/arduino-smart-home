// 4x4 matrix keypad wiring/mapping detector.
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
// The sketch prints which two keypad wires are connected by that key.

const byte KEY_LINE_COUNT = 8;
const byte keyPins[KEY_LINE_COUNT] = {3, 4, 5, 6, 7, 8, 9, 10};

byte lastA = 0;
byte lastB = 0;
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

void setup() {
  Serial.begin(9600);
  releaseAllLines();
  Serial.println("4x4 keypad mapping detector");
  Serial.println("Press one key at a time.");
  Serial.println("Output format: WIRE A <-> WIRE B");
}

void loop() {
  byte lineA = 0;
  byte lineB = 0;

  if (!detectPressedPair(lineA, lineB)) {
    lastA = 0;
    lastB = 0;
    return;
  }

  unsigned long now = millis();
  if (lineA == lastA && lineB == lastB && now - lastPrintAt < 500) {
    return;
  }

  lastA = lineA;
  lastB = lineB;
  lastPrintAt = now;

  Serial.print("WIRE ");
  Serial.print(lineA);
  Serial.print(" <-> WIRE ");
  Serial.println(lineB);
}
