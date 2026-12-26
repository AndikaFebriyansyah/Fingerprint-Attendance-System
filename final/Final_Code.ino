// === LIBRARY ===
#include <Adafruit_Fingerprint.h>   // Fingerprint (AS608)
#include <RTClib.h>                 // RTC DS3231
#include <Adafruit_GFX.h>           // OLED 0.96
#include <Adafruit_SSD1306.h>       
#include <WiFi.h>                   // WiFi
#include <HTTPClient.h>             // Spreadsheet
#include <ArduinoJson.h>
#include <vector>
#include <map>

#include "bitmaps.h"

// === WiFi Setup ===

#define WIFI_SSID     "POS JAGA"
#define WIFI_PASSWORD "135865..."
#define SCRIPT_URL    "https://script.google.com/macros/....."

#define BITMAP(name) name##_bits, name##_width, name##_height

// Pins (OLED and RTC share I2C: SDA 21, SCL 22)
constexpr uint8_t PIN_FP_RX     = 16;
constexpr uint8_t PIN_FP_TX     = 17;
constexpr uint8_t PIN_LED_GREEN = 25;
constexpr uint8_t PIN_LED_RED   = 26;
constexpr uint8_t PIN_BUZZER    = 27;
constexpr uint8_t PIN_BUTTON    = 32;

constexpr int SCREEN_WIDTH  = 128;
constexpr int SCREEN_HEIGHT = 64;

constexpr unsigned long SYNC_INTERVAL_MS       = 7000;
constexpr unsigned long DELETE_TIMEOUT_MS      = 60000;
constexpr unsigned long ATTENDANCE_COOLDOWN_MS = 600000;
constexpr uint8_t       DAILY_RESTART_HOUR     = 3;

enum class SystemMode { Attendance, Enrollment, Delete };
enum class ScanState { Idle, Scanning, Error, Invalid, Valid };
enum class EnrollStep { Start, FirstScan, SecondScan };

struct Visitor {
  String id;
  String name;
};

HardwareSerial fingerSerial(2);
Adafruit_Fingerprint finger(&fingerSerial);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
RTC_DS3231 rtc;

SystemMode mode       = SystemMode::Attendance;
ScanState  scanState  = ScanState::Idle;
EnrollStep enrollStep = EnrollStep::Start;

std::vector<Visitor> enrollQueue;
std::map<String, String> visitorNames;
std::map<int, unsigned long> lastScanTimes;

unsigned long lastSyncAt      = 0;
unsigned long deleteStartedAt = 0;

// ---------- Display and feedback ----------

void printCentered(const String &text, int y) {
  display.setTextSize(1);
  display.setTextColor(WHITE);
  display.setCursor((SCREEN_WIDTH - static_cast<int>(text.length()) * 6) / 2, y);
  display.print(text);
}

void showMessage(const String &line1, const String &line2 = "", const String &line3 = "") {
  display.clearDisplay();
  if (line2.isEmpty()) {
    printCentered(line1, 29);
  } else {
    printCentered(line1, 5);
    printCentered(line2, 25);
    printCentered(line3, 45);
  }
  display.display();
}

void showBitmap(const uint8_t *bitmap, uint8_t width, uint8_t height, const char *label) {
  display.clearDisplay();
  display.drawBitmap((SCREEN_WIDTH - width) / 2, 0, bitmap, width, height, WHITE);
  display.setTextSize(1);
  display.setTextColor(WHITE);
  display.setCursor(0, SCREEN_HEIGHT - 10);
  display.print(label);
  display.display();
}

void signal(uint8_t ledPin, int beeps) {
  for (int i = 0; i < beeps; i++) {
    digitalWrite(ledPin, HIGH);
    digitalWrite(PIN_BUZZER, HIGH);
    delay(300);
    digitalWrite(ledPin, LOW);
    digitalWrite(PIN_BUZZER, LOW);
    if (i < beeps - 1) delay(300);
  }
}

void signalModeChange() {
  signal(PIN_LED_RED, 1);
  signal(PIN_LED_GREEN, 1);
}

void halt(const char *message) {
  Serial.println(message);
  showMessage(message);
  while (true) delay(1000);
}

// ---------- Backend communication ----------

void postAction(const char *action, int id) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("No Wi-Fi, '%s' for ID %d was not sent\n", action, id);
    return;
  }

  StaticJsonDocument<128> doc;
  doc["action"] = action;
  doc["id"] = id;
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  http.begin(SCRIPT_URL);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(body);
  Serial.printf("%s ID %d -> HTTP %d\n", action, id, code);
  http.end();
}

String fetchSystemUpdate() {
  HTTPClient http;
  http.begin(String(SCRIPT_URL) + "?action=getSystemUpdate");
  // Apps Script answers GET requests with a redirect
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000);

  int code = http.GET();
  String payload = code == HTTP_CODE_OK ? http.getString() : "";
  if (payload.isEmpty()) Serial.printf("Sync failed, HTTP %d\n", code);
  http.end();
  return payload;
}

// Applies pending deletions, then refreshes the name cache and enrollment queue
void syncWithServer() {
  if (WiFi.status() != WL_CONNECTED) return;

  String payload = fetchSystemUpdate();
  if (payload.isEmpty()) return;

  DynamicJsonDocument doc(16384);
  if (deserializeJson(doc, payload)) {
    Serial.println("Invalid JSON from server");
    return;
  }

  for (JsonVariant item : doc["delete"].as<JsonArray>()) {
    int id = item.as<int>();
    if (id > 0 && finger.deleteModel(id) == FINGERPRINT_OK) {
      lastScanTimes.erase(id);
      Serial.printf("ID %d deleted from sensor\n", id);
    }
  }

  visitorNames.clear();
  for (JsonObject item : doc["memory"].as<JsonArray>()) {
    visitorNames[item["id"].as<String>()] = item["name"].as<String>();
  }

  enrollQueue.clear();
  for (JsonObject item : doc["register"].as<JsonArray>()) {
    enrollQueue.push_back({item["id"].as<String>(), item["name"].as<String>()});
  }
}

// ---------- Modes ----------

void returnToAttendance() {
  showMessage("ATTENDANCE MODE");
  signalModeChange();
  mode = SystemMode::Attendance;
  scanState = ScanState::Idle;
  enrollStep = EnrollStep::Start;
  enrollQueue.clear();
}

void handleAttendance() {
  switch (scanState) {
    case ScanState::Idle:
      showBitmap(BITMAP(FingerStart), "Ready");
      if (finger.getImage() == FINGERPRINT_OK) {
        showBitmap(BITMAP(FingerScan), "Scanning...");
        scanState = ScanState::Scanning;
      }
      break;

    case ScanState::Scanning: {
      if (finger.image2Tz() != FINGERPRINT_OK) {
        scanState = ScanState::Error;
        break;
      }
      if (finger.fingerFastSearch() != FINGERPRINT_OK) {
        scanState = ScanState::Invalid;
        break;
      }
      int id = finger.fingerID;
      if (lastScanTimes.count(id) && millis() - lastScanTimes[id] < ATTENDANCE_COOLDOWN_MS) {
        showMessage("Already recorded");
        signal(PIN_LED_RED, 3);
        scanState = ScanState::Idle;
        break;
      }
      lastScanTimes[id] = millis();
      scanState = ScanState::Valid;
      break;
    }

    case ScanState::Error:
      showBitmap(BITMAP(FingerFailed), "Error");
      signal(PIN_LED_RED, 3);
      scanState = ScanState::Idle;
      break;

    case ScanState::Invalid:
      showBitmap(BITMAP(FingerInvalid), "Invalid");
      signal(PIN_LED_RED, 2);
      scanState = ScanState::Idle;
      break;

    case ScanState::Valid: {
      int id = finger.fingerID;
      showBitmap(BITMAP(FingerValid), "Valid");
      postAction("attendance", id);

      auto found = visitorNames.find(String(id));
      String name = found != visitorNames.end() ? found->second : "Unknown";
      showMessage("Hello", name, "ID: " + String(id));
      signal(PIN_LED_GREEN, 1);
      delay(500);
      scanState = ScanState::Idle;
      break;
    }
  }
}

void failEnrollment(const uint8_t *bitmap, const char *label, int beeps) {
  showBitmap(bitmap, FingerFailed_width, FingerFailed_height, label);
  digitalWrite(PIN_LED_GREEN, LOW);
  signal(PIN_LED_RED, beeps);
  enrollStep = EnrollStep::Start;  // retry the same visitor
}

void handleEnrollment() {
  if (enrollQueue.empty()) {
    returnToAttendance();
    return;
  }
  const Visitor visitor = enrollQueue.front();
  const int id = visitor.id.toInt();

  switch (enrollStep) {
    case EnrollStep::Start:
      showMessage("ENROLLMENT", visitor.name, visitor.id);
      delay(5000);
      enrollStep = EnrollStep::FirstScan;
      break;

    case EnrollStep::FirstScan:
      showBitmap(BITMAP(FingerStart), "Place finger");
      if (finger.getImage() != FINGERPRINT_OK) break;

      showBitmap(BITMAP(FingerScan), "Scanning...");
      if (finger.image2Tz(1) != FINGERPRINT_OK) {
        failEnrollment(FingerFailed_bits, "Scan failed", 2);
        break;
      }
      showMessage("Remove finger");
      delay(1000);
      digitalWrite(PIN_LED_GREEN, HIGH);
      digitalWrite(PIN_BUZZER, HIGH);
      delay(300);
      digitalWrite(PIN_BUZZER, LOW);
      showMessage("Place it again");
      delay(1000);
      enrollStep = EnrollStep::SecondScan;
      break;

    case EnrollStep::SecondScan:
      if (finger.getImage() != FINGERPRINT_OK) break;

      showBitmap(BITMAP(FingerScan), "Scanning...");
      if (finger.image2Tz(2) != FINGERPRINT_OK || finger.createModel() != FINGERPRINT_OK) {
        failEnrollment(FingerInvalid_bits, "No match", 3);
        break;
      }
      if (finger.storeModel(id) != FINGERPRINT_OK) {
        failEnrollment(FingerFailed_bits, "Save failed", 2);
        break;
      }
      showBitmap(BITMAP(FingerValid), "Success");
      postAction("registerConfirm", id);
      enrollQueue.erase(enrollQueue.begin());
      delay(500);
      digitalWrite(PIN_LED_GREEN, LOW);
      digitalWrite(PIN_BUZZER, HIGH);
      delay(300);
      digitalWrite(PIN_BUZZER, LOW);
      enrollStep = EnrollStep::Start;
      break;
  }
}

void handleDelete() {
  showBitmap(BITMAP(FingerStart), "Place finger");
  if (finger.getImage() != FINGERPRINT_OK) return;

  showBitmap(BITMAP(FingerScan), "Scanning...");
  if (finger.image2Tz() != FINGERPRINT_OK || finger.fingerFastSearch() != FINGERPRINT_OK) {
    showBitmap(BITMAP(FingerInvalid), "Not recognized");
    signal(PIN_LED_RED, 3);
  } else {
    int id = finger.fingerID;
    if (finger.deleteModel(id) == FINGERPRINT_OK) {
      showBitmap(BITMAP(FingerValid), "Deleted");
      signal(PIN_LED_GREEN, 1);
      postAction("deleteConfirm", id);
      lastScanTimes.erase(id);
    } else {
      showBitmap(BITMAP(FingerFailed), "Delete failed");
      signal(PIN_LED_RED, 2);
    }
  }
  returnToAttendance();
}

// ---------- System ----------

bool buttonPressed() {
  static bool lastReading = HIGH;
  static unsigned long changedAt = 0;

  bool reading = digitalRead(PIN_BUTTON);
  if (reading != lastReading) changedAt = millis();
  lastReading = reading;

  return reading == LOW && millis() - changedAt > 50;
}

void restartDaily() {
  static unsigned long checkedAt = 0;
  if (millis() - checkedAt < 5000) return;
  checkedAt = millis();

  DateTime now = rtc.now();
  if (now.hour() == DAILY_RESTART_HOUR && now.minute() == 0 && now.second() < 10) {
    showMessage("RESTARTING");
    ESP.restart();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED not found");
    while (true) delay(1000);
  }

  showBitmap(BITMAP(WifiStart), "Connecting...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  showBitmap(BITMAP(WifiConnected), "Wi-Fi connected");

  fingerSerial.begin(57600, SERIAL_8N1, PIN_FP_RX, PIN_FP_TX);
  finger.begin(57600);
  if (!finger.verifyPassword()) halt("Sensor not found");

  if (!rtc.begin()) halt("RTC not found");
  if (rtc.lostPower()) rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));

  syncWithServer();
  showMessage("SYSTEM READY");
  signal(PIN_LED_GREEN, 1);
}

void loop() {
  restartDaily();

  if (mode == SystemMode::Attendance) {
    if (buttonPressed()) {
      showMessage("DELETE MODE");
      signalModeChange();
      mode = SystemMode::Delete;
      deleteStartedAt = millis();
    } else {
      if (enrollQueue.empty() && millis() - lastSyncAt > SYNC_INTERVAL_MS) {
        syncWithServer();
        lastSyncAt = millis();
      }
      if (!enrollQueue.empty()) {
        showMessage("ENROLLMENT MODE");
        signalModeChange();
        mode = SystemMode::Enrollment;
      }
    }
  } else if (mode == SystemMode::Delete && millis() - deleteStartedAt > DELETE_TIMEOUT_MS) {
    showMessage("TIMEOUT");
    returnToAttendance();
  }

  switch (mode) {
    case SystemMode::Attendance: handleAttendance(); break;
    case SystemMode::Enrollment: handleEnrollment(); break;
    case SystemMode::Delete:     handleDelete();     break;
  }
}
