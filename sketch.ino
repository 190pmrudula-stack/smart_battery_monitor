// Smart Battery Monitor - Megamp internship hardware task
// Board: ESP32 DevKit V1 (Wokwi)
//
// Core 1 (loop): reads sensors every 2 s, drives LEDs/buzzer, prints the status line.
// Core 0 (cloudTask): uploads the newest reading to Firebase every 10 s.
// Keeping the network on its own task means a slow or dropped Wi-Fi link
// never delays the LEDs or the Serial output.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "DHTesp.h"

// ---------- Settings ----------
const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";
// Realtime Database URL from the Firebase console (no trailing slash).
// Test mode needs no API key, so no secrets are stored here.
const char* FIREBASE_URL  = "https://YOUR-PROJECT-default-rtdb.asia-southeast1.firebasedatabase.app";
const char* ROLL_NO       = "YOUR_ROLLNO";

// ---------- Pin map (from the task sheet) ----------
const int PIN_BATTERY = 34;  // potentiometer acting as the battery
const int PIN_DHT     = 15;
const int PIN_LED_G   = 25;
const int PIN_LED_Y   = 26;
const int PIN_LED_R   = 27;
const int PIN_BUZZER  = 13;

// ---------- Timing ----------
const unsigned long SAMPLE_INTERVAL_MS = 2000;
const unsigned long UPLOAD_INTERVAL_MS = 10000;
const unsigned long WIFI_RETRY_MS      = 30000;
const int           BUZZER_FREQ_HZ     = 2000;

// ---------- Thresholds (float literals so 12.40 compares as GOOD) ----------
const float OVERHEAT_TEMP_C = 45.0f;
const float CRITICAL_BELOW_V = 11.8f;
const float GOOD_FROM_V      = 12.4f;

enum BatteryState { STATE_GOOD, STATE_LOW, STATE_CRITICAL, STATE_OVERHEAT };
const char* STATE_NAMES[] = { "GOOD", "LOW", "CRITICAL", "OVERHEAT" };

struct Reading {
  float v;
  float t;
  BatteryState state;
  unsigned long ms;
};

DHTesp dht;

// Shared between loop() and cloudTask()
portMUX_TYPE readingLock = portMUX_INITIALIZER_UNLOCKED;
Reading latestReading;
bool hasReading = false;

// ---------- Sensors ----------
float readVoltage() {
  int raw = analogRead(PIN_BATTERY);
  float v = raw / 4095.0f * 15.0f;
  return roundf(v * 100.0f) / 100.0f;      // 2 decimals
}

// Returns NAN until the DHT22 has given at least one valid reading.
float readTemperature() {
  static float lastValid = NAN;
  float t = dht.getTemperature();
  if (!isnan(t)) {
    lastValid = roundf(t * 10.0f) / 10.0f; // 1 decimal
  }
  return lastValid;
}

// Checked in the order given by the task sheet.
BatteryState classify(float v, float t) {
  if (t > OVERHEAT_TEMP_C)  return STATE_OVERHEAT;
  if (v < CRITICAL_BELOW_V) return STATE_CRITICAL;
  if (v < GOOD_FROM_V)      return STATE_LOW;
  return STATE_GOOD;
}

// ---------- Outputs ----------
void showState(BatteryState state) {
  static bool buzzerOn = false;

  // Only one LED is ever on.
  digitalWrite(PIN_LED_G, state == STATE_GOOD);
  digitalWrite(PIN_LED_Y, state == STATE_LOW);
  digitalWrite(PIN_LED_R, state == STATE_CRITICAL || state == STATE_OVERHEAT);

  bool wantBuzzer = (state == STATE_OVERHEAT);
  if (wantBuzzer != buzzerOn) {            // change the tone only on a state change
    if (wantBuzzer) tone(PIN_BUZZER, BUZZER_FREQ_HZ);
    else            noTone(PIN_BUZZER);
    buzzerOn = wantBuzzer;
  }
}

// ---------- Wi-Fi ----------
void keepWiFiAlive() {
  static bool wasConnected = false;
  static unsigned long lastAttempt = 0;

  bool connected = (WiFi.status() == WL_CONNECTED);
  if (connected != wasConnected) {
    Serial.println(connected ? "WiFi connected" : "WiFi disconnected");
    wasConnected = connected;
  }
  if (connected) {
    lastAttempt = millis();                // reset the retry timer while connected
  } else if (millis() - lastAttempt >= WIFI_RETRY_MS) {
    lastAttempt = millis();
    WiFi.reconnect();                      // gentle retry; doesn't cancel a connect in progress
  }
}

// ---------- Firebase ----------
bool sendToFirebase(const char* method, const String& path, const String& body) {
  WiFiClientSecure client;
  client.setInsecure();                    // simulation only: skip certificate check
  HTTPClient http;
  http.setTimeout(5000);

  if (!http.begin(client, String(FIREBASE_URL) + path)) return false;
  http.addHeader("Content-Type", "application/json");
  int code = http.sendRequest(method, body);
  http.end();
  return code == 200;
}

void uploadReading(const Reading& r) {
  char json[96];
  snprintf(json, sizeof(json), "{\"v\":%.2f,\"t\":%.1f,\"state\":\"%s\",\"ms\":%lu}",
           r.v, r.t, STATE_NAMES[r.state], r.ms);

  String base = String("/devices/") + ROLL_NO;
  bool ok = sendToFirebase("PUT",  base + "/latest.json",  json)   // replace latest
         && sendToFirebase("POST", base + "/history.json", json);  // append to history
  if (!ok) Serial.println("Firebase upload failed");
}

void cloudTask(void*) {
  unsigned long lastUpload = 0;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED && millis() - lastUpload >= UPLOAD_INTERVAL_MS) {
      Reading r;
      bool ready;
      portENTER_CRITICAL(&readingLock);
      r = latestReading;
      ready = hasReading;
      portEXIT_CRITICAL(&readingLock);

      if (ready) {
        lastUpload = millis();
        uploadReading(r);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------- Main ----------
void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_Y, OUTPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  analogReadResolution(12);                // 0..4095

  dht.setup(PIN_DHT, DHTesp::DHT22);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 6);
  Serial.println("Connecting to WiFi...");

  xTaskCreatePinnedToCore(cloudTask, "cloud", 8192, nullptr, 1, nullptr, 0);
}

void loop() {
  static unsigned long lastSample = 0;

  keepWiFiAlive();

  if (millis() - lastSample < SAMPLE_INTERVAL_MS) return;
  lastSample = millis();

  float v = readVoltage();
  float t = readTemperature();
  if (isnan(t)) {
    Serial.println("Waiting for DHT22...");
    return;
  }

  BatteryState state = classify(v, t);
  showState(state);

  char line[48];
  snprintf(line, sizeof(line), "V=%.2f,T=%.1f,STATE=%s", v, t, STATE_NAMES[state]);
  Serial.println(line);

  portENTER_CRITICAL(&readingLock);
  latestReading = { v, t, state, lastSample };
  hasReading = true;
  portEXIT_CRITICAL(&readingLock);
}
