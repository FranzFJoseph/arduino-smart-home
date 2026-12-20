#include <SPI.h>
#include <MFRC522.h>
#include <EEPROM.h>

// UNO signal assignments for RFID-RC522. See docs/wiring.md for level shifting.
// RC522 SDA/SS -> D10
// RC522 SCK    -> D13
// RC522 MOSI   -> D11
// RC522 MISO   -> D12
// RC522 RST    -> D9
// RC522 3.3V   -> 3.3V
// RC522 GND    -> GND
// RC522 IRQ    -> not connected
const byte RFID_SS_PIN = 10;
const byte RFID_RST_PIN = 9;

MFRC522 rfid(RFID_SS_PIN, RFID_RST_PIN);

const byte MAX_UID_SIZE = 10;
const byte MAX_AUTH_CARDS = 6;

const byte EEPROM_MAGIC_ADDR = 0;
const byte EEPROM_VERSION_ADDR = 1;
const byte EEPROM_COUNT_ADDR = 2;
const byte EEPROM_RECORD_START = 8;
const byte EEPROM_RECORD_SIZE = 1 + MAX_UID_SIZE;
const byte EEPROM_MAGIC = 0x52;   // 'R'
const byte EEPROM_VERSION = 0x01;

struct CardUid {
  byte size;
  byte bytes[MAX_UID_SIZE];
};

CardUid authorizedCards[MAX_AUTH_CARDS];
byte authorizedCount = 0;

bool enrollNextCard = false;
unsigned long enrollDeadlineMs = 0;

void setup() {
  Serial.begin(9600);
  while (!Serial) {
    ; // For boards with native USB. UNO continues immediately.
  }

  SPI.begin();
  rfid.PCD_Init();
  delay(80);

  loadAuthorizedCards();

  Serial.println(F(""));
  Serial.println(F("RFID door access test started."));
  Serial.println(F("Pins: SDA/SS=D10, RST=D9, MOSI=D11, MISO=D12, SCK=D13, VCC=3.3V, GND=GND."));
  printReaderInfo();
  printHelp();
  listAuthorizedCards();
}

void loop() {
  handleSerialCommands();

  if (enrollNextCard && millis() > enrollDeadlineMs) {
    enrollNextCard = false;
    Serial.println(F("ENROLL_TIMEOUT"));
  }

  CardUid scanned;
  if (!readCard(scanned)) {
    return;
  }

  Serial.print(F("CARD_UID_HEX="));
  printUidHex(scanned);
  Serial.println();

  Serial.print(F("CARD_UID_CPP={"));
  printUidCppArray(scanned);
  Serial.println(F("};"));

  if (enrollNextCard) {
    enrollNextCard = false;
    enrollCard(scanned);
    return;
  }

  if (isAuthorized(scanned)) {
    Serial.println(F("ACCESS_GRANTED"));
    onAccessGranted(scanned);
  } else {
    Serial.println(F("ACCESS_DENIED"));
    if (authorizedCount == 0) {
      Serial.println(F("NO_AUTHORIZED_CARD. Type 'e' in Serial Monitor, press Enter, then scan the card to enroll."));
    }
    onAccessDenied(scanned);
  }

  delay(350);
}

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char ch = Serial.read();
    if (ch == '\r' || ch == '\n' || ch == ' ') {
      continue;
    }

    if (ch == 'e' || ch == 'E') {
      enrollNextCard = true;
      enrollDeadlineMs = millis() + 15000UL;
      Serial.println(F("ENROLL_READY: scan one card within 15 seconds."));
    } else if (ch == 'l' || ch == 'L') {
      listAuthorizedCards();
    } else if (ch == 'c' || ch == 'C') {
      clearAuthorizedCards();
    } else if (ch == 'h' || ch == 'H' || ch == '?') {
      printHelp();
    } else {
      Serial.println(F("UNKNOWN_COMMAND. Type 'h' for help."));
    }
  }
}

bool readCard(CardUid &out) {
  if (!rfid.PICC_IsNewCardPresent()) {
    return false;
  }
  if (!rfid.PICC_ReadCardSerial()) {
    return false;
  }

  out.size = rfid.uid.size;
  if (out.size > MAX_UID_SIZE) {
    out.size = MAX_UID_SIZE;
  }

  for (byte i = 0; i < MAX_UID_SIZE; i++) {
    out.bytes[i] = 0;
  }
  for (byte i = 0; i < out.size; i++) {
    out.bytes[i] = rfid.uid.uidByte[i];
  }

  MFRC522::PICC_Type piccType = rfid.PICC_GetType(rfid.uid.sak);
  Serial.print(F("CARD_TYPE="));
  Serial.println(rfid.PICC_GetTypeName(piccType));

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  return true;
}

void loadAuthorizedCards() {
  authorizedCount = 0;

  if (EEPROM.read(EEPROM_MAGIC_ADDR) != EEPROM_MAGIC ||
      EEPROM.read(EEPROM_VERSION_ADDR) != EEPROM_VERSION) {
    saveAuthorizedCards();
    return;
  }

  byte savedCount = EEPROM.read(EEPROM_COUNT_ADDR);
  if (savedCount > MAX_AUTH_CARDS) {
    savedCount = MAX_AUTH_CARDS;
  }

  for (byte slot = 0; slot < savedCount; slot++) {
    int base = EEPROM_RECORD_START + slot * EEPROM_RECORD_SIZE;
    byte uidSize = EEPROM.read(base);
    if (uidSize == 0 || uidSize > MAX_UID_SIZE) {
      continue;
    }

    authorizedCards[authorizedCount].size = uidSize;
    for (byte i = 0; i < MAX_UID_SIZE; i++) {
      authorizedCards[authorizedCount].bytes[i] = EEPROM.read(base + 1 + i);
    }
    authorizedCount++;
  }
}

void saveAuthorizedCards() {
  EEPROM.update(EEPROM_MAGIC_ADDR, EEPROM_MAGIC);
  EEPROM.update(EEPROM_VERSION_ADDR, EEPROM_VERSION);
  EEPROM.update(EEPROM_COUNT_ADDR, authorizedCount);

  for (byte slot = 0; slot < MAX_AUTH_CARDS; slot++) {
    int base = EEPROM_RECORD_START + slot * EEPROM_RECORD_SIZE;
    if (slot < authorizedCount) {
      EEPROM.update(base, authorizedCards[slot].size);
      for (byte i = 0; i < MAX_UID_SIZE; i++) {
        EEPROM.update(base + 1 + i, authorizedCards[slot].bytes[i]);
      }
    } else {
      EEPROM.update(base, 0);
      for (byte i = 0; i < MAX_UID_SIZE; i++) {
        EEPROM.update(base + 1 + i, 0);
      }
    }
  }
}

void enrollCard(const CardUid &uid) {
  if (isAuthorized(uid)) {
    Serial.println(F("ENROLL_SKIPPED_ALREADY_AUTHORIZED"));
    return;
  }

  if (authorizedCount >= MAX_AUTH_CARDS) {
    Serial.println(F("ENROLL_FAILED_CARD_LIST_FULL"));
    return;
  }

  authorizedCards[authorizedCount] = uid;
  authorizedCount++;
  saveAuthorizedCards();

  Serial.print(F("ENROLL_OK_SLOT="));
  Serial.println(authorizedCount);
  listAuthorizedCards();
}

void clearAuthorizedCards() {
  authorizedCount = 0;
  saveAuthorizedCards();
  enrollNextCard = false;
  Serial.println(F("AUTHORIZED_CARDS_CLEARED"));
}

bool isAuthorized(const CardUid &uid) {
  for (byte i = 0; i < authorizedCount; i++) {
    if (uidEquals(uid, authorizedCards[i])) {
      return true;
    }
  }
  return false;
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

void printReaderInfo() {
  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  Serial.print(F("MFRC522_VERSION=0x"));
  if (version < 0x10) {
    Serial.print(F("0"));
  }
  Serial.println(version, HEX);

  if (version == 0x00 || version == 0xFF) {
    Serial.println(F("WARNING: reader not detected. Check 3.3V/GND/SPI/RST wiring."));
  }
}

void printHelp() {
  Serial.println(F(""));
  Serial.println(F("Commands in Serial Monitor:"));
  Serial.println(F("  e  - enroll next scanned card into EEPROM"));
  Serial.println(F("  l  - list authorized cards"));
  Serial.println(F("  c  - clear all authorized cards"));
  Serial.println(F("  h  - print this help"));
  Serial.println(F(""));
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

void printUidCppArray(const CardUid &uid) {
  for (byte i = 0; i < uid.size; i++) {
    Serial.print(F("0x"));
    if (uid.bytes[i] < 0x10) {
      Serial.print(F("0"));
    }
    Serial.print(uid.bytes[i], HEX);
    if (i + 1 < uid.size) {
      Serial.print(F(", "));
    }
  }
}

void onAccessGranted(const CardUid &uid) {
  (void)uid;
  // Servo is not connected yet. Later, put door-open logic here.
  Serial.println(F("ACTION_PLACEHOLDER: servo not connected yet."));
}

void onAccessDenied(const CardUid &uid) {
  (void)uid;
  // Later, add buzzer/display feedback here.
  Serial.println(F("ACTION_PLACEHOLDER: deny feedback not connected yet."));
}
