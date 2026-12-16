#include <SPI.h>
#include <Wire.h>
#include <MFRC522.h>
#include <Servo.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>

// Arduino Mega 2560. D6 drives a visible demo LED ONLY.
const byte IR = 2, TRIG = 3, ECHO = 4, SERVO = 5, LED = 6;
const byte LID = 7, BUZZER = 8, DHT_PIN = 9, SS_PIN = 53, RST = 49;
const byte SMOKE = 22;
const byte OPEN_ANGLE = 90, CLOSED_ANGLE = 0;
const unsigned long CYCLE_MS = 10000, PICKUP_MS = 10000;
const char ALLOWED_UID[] = "REPLACE_WITH_CARD_UID";

MFRC522 rfid(SS_PIN, RST);
Servo lid;
DHT dht(DHT_PIN, DHT11);
LiquidCrystal_I2C lcd(0x27, 16, 2);

enum State { IDLE, LOADING, CLOSING, DEMO_CYCLE, SCAN_CARD, PICKUP, FAULT };
State state = IDLE;
unsigned long entered = 0, lastDisplay = 0, itemSince = 0;

bool lidClosed() { return digitalRead(LID) == LOW; }
bool smokeAlert() { return digitalRead(SMOKE) == LOW; }

float distanceCM() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long us = pulseIn(ECHO, HIGH, 25000);
  return us ? us * 0.01715f : -1;
}

void setState(State next) {
  digitalWrite(LED, LOW);
  noTone(BUZZER);
  digitalWrite(BUZZER, LOW);
  state = next;
  entered = millis();
  itemSince = 0;
  lcd.clear();
  switch (state) {
    case IDLE: lcd.print("Ready"); lid.write(CLOSED_ANGLE); break;
    case LOADING: lcd.print("Insert item"); lid.write(OPEN_ANGLE); break;
    case CLOSING: lcd.print("Closing lid"); lid.write(CLOSED_ANGLE); break;
    case DEMO_CYCLE: lcd.print("Demo cycle"); break;
    case SCAN_CARD: lcd.print("Scan RFID card"); break;
    case PICKUP: lcd.print("Collect item"); lid.write(OPEN_ANGLE); break;
    case FAULT: lcd.print("FAULT: reset"); digitalWrite(BUZZER, HIGH); break;
  }
}

String cardUID() {
  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) return "";
  String uid;
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 16) uid += '0';
    uid += String(rfid.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  Serial.println("Card UID: " + uid);
  return uid;
}

void showEnvironment() {
  if (millis() - lastDisplay < 2500) return;
  lastDisplay = millis();
  float t = dht.readTemperature(), h = dht.readHumidity();
  lcd.setCursor(0, 1);
  lcd.print("                ");
  lcd.setCursor(0, 1);
  if (isnan(t) || isnan(h)) lcd.print("DHT unavailable");
  else {
    lcd.print(t, 0); lcd.print("C  "); lcd.print(h, 0); lcd.print("% RH");
  }
}

void setup() {
  digitalWrite(LED, LOW); pinMode(LED, OUTPUT);
  digitalWrite(BUZZER, LOW); pinMode(BUZZER, OUTPUT);
  pinMode(IR, INPUT_PULLUP); pinMode(LID, INPUT_PULLUP);
  pinMode(SMOKE, INPUT_PULLUP);
  pinMode(TRIG, OUTPUT); pinMode(ECHO, INPUT);
  Serial.begin(9600); Serial1.begin(9600);
  SPI.begin(); rfid.PCD_Init();
  dht.begin(); lcd.init(); lcd.backlight();
  lid.attach(SERVO);
  setState(IDLE);
}

void loop() {
  if (smokeAlert() && state != FAULT) setState(FAULT);
  if ((state == DEMO_CYCLE || state == SCAN_CARD) && !lidClosed()) setState(FAULT);
  unsigned long elapsed = millis() - entered;
  switch (state) {
    case IDLE:
      if (digitalRead(IR) == LOW) {
        setState(LOADING);
        tone(BUZZER, 2000, 150);
      }
      break;
    case LOADING: {
      float cm = distanceCM();
      if (cm > 0 && cm < 10) {
        if (!itemSince) itemSince = millis();
        if (millis() - itemSince >= 500) setState(CLOSING);
      } else itemSince = 0;
      if (state == LOADING && elapsed >= 30000) setState(FAULT);
      break;
    }
    case CLOSING:
      if (elapsed >= 1000 && lidClosed()) setState(DEMO_CYCLE);
      else if (elapsed >= 5000) setState(FAULT);
      break;
    case DEMO_CYCLE:
      if (elapsed >= CYCLE_MS) setState(SCAN_CARD);
      else if (lidClosed() && !smokeAlert()) digitalWrite(LED, HIGH);
      break;
    case SCAN_CARD: {
      String uid = cardUID();
      if (uid.length() && uid == ALLOWED_UID) {
        Serial1.println("ATTENDANCE," + uid + "," + String(millis() / 1000));
        Serial.println("Attendance recorded: " + uid);
        setState(PICKUP);
      } else if (uid.length()) tone(BUZZER, 500, 200);
      break;
    }
    case PICKUP:
      if (elapsed >= PICKUP_MS) {
        float cm = distanceCM();
        if (cm >= 10 && digitalRead(IR) == HIGH) setState(IDLE);
        else if (elapsed >= 30000) setState(FAULT);
      }
      break;
    case FAULT:
      break;
  }
  // Enroll a card from the Serial Monitor while idle.
  if (state == IDLE) cardUID();
  if (state != DEMO_CYCLE) showEnvironment();
}
