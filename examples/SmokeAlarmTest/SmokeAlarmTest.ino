// Smoke sensor + active buzzer alarm test for Arduino UNO.
//
// Temporary wiring:
// Smoke sensor S/AO -> A0
// Smoke sensor VCC  -> 5V
// Smoke sensor GND  -> GND
// Active buzzer S   -> D8
// Active buzzer VCC -> 5V
// Active buzzer GND -> GND
//
// The active buzzer in the teaching example is active LOW:
// LOW = sound, HIGH = silent.

const byte SMOKE_PIN = A0;
const byte BUZZER_PIN = 8;

const bool BUZZER_ACTIVE_LOW = true;

// Start with the same threshold as the teaching example.
// Adjust after observing Serial Monitor baseline values.
int smokeThreshold = 600;

const unsigned long WARMUP_MS = 30000UL;
const unsigned long SAMPLE_INTERVAL_MS = 200UL;
const unsigned long PRINT_INTERVAL_MS = 1000UL;
const unsigned long ALARM_BEEP_ON_MS = 160UL;
const unsigned long ALARM_BEEP_OFF_MS = 240UL;

unsigned long startedMs = 0;
unsigned long lastSampleMs = 0;
unsigned long lastPrintMs = 0;
unsigned long lastBeepToggleMs = 0;

int smokeRaw = 0;
int smokeFiltered = 0;
bool alarmActive = false;
bool buzzerOn = false;

void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  setBuzzer(false);

  Serial.begin(9600);
  startedMs = millis();

  smokeRaw = analogRead(SMOKE_PIN);
  smokeFiltered = smokeRaw;

  Serial.println(F("Smoke alarm test started."));
  Serial.println(F("Wiring: smoke AO->A0, active buzzer S->D8."));
  Serial.println(F("Commands: '+' increase threshold, '-' decrease threshold, 's' show status, 'q' silence while not alarming."));
  Serial.print(F("Initial threshold="));
  Serial.println(smokeThreshold);
  Serial.println(F("Sensor warm-up started. Readings may drift for the first 30 seconds."));
}

void loop() {
  handleSerialCommands();

  unsigned long now = millis();

  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;
    smokeRaw = analogRead(SMOKE_PIN);
    // Simple low-pass filter: 7/8 old value + 1/8 new value.
    smokeFiltered = (smokeFiltered * 7 + smokeRaw) / 8;
    alarmActive = isWarmupDone() && (smokeFiltered >= smokeThreshold);
  }

  if (now - lastPrintMs >= PRINT_INTERVAL_MS) {
    lastPrintMs = now;
    printStatus();
  }

  updateBuzzer(now);
}

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char ch = Serial.read();
    if (ch == '\r' || ch == '\n' || ch == ' ') {
      continue;
    }

    if (ch == '+') {
      smokeThreshold += 25;
      if (smokeThreshold > 1023) {
        smokeThreshold = 1023;
      }
      printThreshold();
    } else if (ch == '-') {
      smokeThreshold -= 25;
      if (smokeThreshold < 0) {
        smokeThreshold = 0;
      }
      printThreshold();
    } else if (ch == 's' || ch == 'S') {
      printStatus();
    } else if (ch == 'q' || ch == 'Q') {
      if (!alarmActive) {
        setBuzzer(false);
      }
      Serial.println(F("Buzzer silenced if alarm is inactive."));
    } else {
      Serial.println(F("Unknown command. Use '+', '-', 's', or 'q'."));
    }
  }
}

void updateBuzzer(unsigned long now) {
  if (!alarmActive) {
    setBuzzer(false);
    return;
  }

  unsigned long interval = buzzerOn ? ALARM_BEEP_ON_MS : ALARM_BEEP_OFF_MS;
  if (now - lastBeepToggleMs >= interval) {
    lastBeepToggleMs = now;
    setBuzzer(!buzzerOn);
  }
}

void setBuzzer(bool on) {
  buzzerOn = on;
  if (BUZZER_ACTIVE_LOW) {
    digitalWrite(BUZZER_PIN, on ? LOW : HIGH);
  } else {
    digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  }
}

bool isWarmupDone() {
  return millis() - startedMs >= WARMUP_MS;
}

void printStatus() {
  Serial.print(F("raw="));
  Serial.print(smokeRaw);
  Serial.print(F(" filtered="));
  Serial.print(smokeFiltered);
  Serial.print(F(" threshold="));
  Serial.print(smokeThreshold);
  Serial.print(F(" warmup="));
  if (isWarmupDone()) {
    Serial.print(F("done"));
  } else {
    unsigned long left = (WARMUP_MS - (millis() - startedMs) + 999UL) / 1000UL;
    Serial.print(left);
    Serial.print(F("s"));
  }
  Serial.print(F(" alarm="));
  Serial.println(alarmActive ? F("ON") : F("OFF"));
}

void printThreshold() {
  Serial.print(F("threshold="));
  Serial.println(smokeThreshold);
}
