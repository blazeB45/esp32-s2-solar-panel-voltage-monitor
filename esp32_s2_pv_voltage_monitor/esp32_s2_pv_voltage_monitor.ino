/*
 * ESP32-S2 solar panel voltage monitor
 *
 * Every SLEEP_SECONDS the node wakes up, measures the panel voltage through a
 * resistor divider and sends it to a local web server. If the server cannot be
 * reached, the reading is stored in flash (SPIFFS) with its timestamp and sent
 * later. Between NIGHT_START_HOUR and NIGHT_END_HOUR the node sleeps until
 * morning without starting WiFi.
 *
 * Write-up: https://esp32-lab.techmediaconsulting.com/projects/esp32-s2-solar-panel-voltage-monitor/
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <SPIFFS.h>
#include <time.h>
#include "secrets.h"   // WIFI_SSID, WIFI_PASSWORD, SERVER_HOST (copy secrets.example.h)

// ============= CONFIGURATION =============
// Use the same ID format on every node (PV_01, PV_02, ...) and do not rename
// a node that already has history on the server.
const char* DEVICE_ID = "PV_01";
const int SERVER_PORT = 80;

// Pins
const int ADC_PIN = 4;   // GPIO4 = ADC1, safe to use with WiFi
const int LED_PIN = 15;  // onboard LED on the S2 mini

// Resistor divider: R1 (top, to the panel +) and R2 (bottom, to GND)
const float R1 = 20000.0;
const float R2 = 1000.0;
// Empirical factor. 0.809 was an estimate: check it against a multimeter at
// two or three panel voltages and adjust it. It is specific to one board and
// one set of resistors, so calibrate every node.
const float CALIBRATION_FACTOR = 0.809;
const float SCALING = ((R1 + R2) / R2) * CALIBRATION_FACTOR;
const float ADC_REFERENCE = 3.30;
const float ADC_MAX = 4095.0;
const float MAX_INPUT_VOLTAGE = 40.0;   // readings above this are clamped

// Timing
const int SLEEP_SECONDS = 300;
const int WIFI_TIMEOUT_SECONDS = 20;
const int SERIAL_WAIT_MS = 500;

// Night mode: from NIGHT_START_HOUR (inclusive) to NIGHT_END_HOUR (exclusive),
// local time. Written for a night that crosses midnight (22 -> 5).
const int NIGHT_START_HOUR = 22;
const int NIGHT_END_HOUR = 5;
// POSIX timezone string with automatic summer time. This one is for Romania
// (EET/EEST). Change it for your country.
const char* TZ_INFO = "EET-2EEST,M3.5.0/3,M10.5.0/4";
const time_t VALID_TIME = 1700000000;   // any clock below this (Nov 2023) is not set yet

// Offline storage
const char* OFFLINE_FILE = "/offline_readings.csv";   // lines: epoch,voltage
const char* TEMP_FILE = "/temp.csv";
const size_t MAX_OFFLINE_BYTES = 60000;   // about 3000 readings, new ones are dropped above this
const int MAX_FLUSH_PER_WAKE = 60;        // limits how long the node stays awake after an outage
// =========================================

void blinkPattern(int count, int delayMs) {
  for (int i = 0; i < count; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(delayMs);
    digitalWrite(LED_PIN, LOW);
    if (i < count - 1) delay(delayMs);
  }
}

// ---------- Time ----------

// The ESP32 keeps the system clock running during deep sleep, so after one
// successful NTP sync the time stays valid between wake-ups, even offline.
// The timezone setting is not kept, so it is set again on every boot.
void setTimezone() {
  setenv("TZ", TZ_INFO, 1);
  tzset();
}

bool timeIsValid() {
  return time(nullptr) > VALID_TIME;
}

bool syncTime() {
  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov", "europe.pool.ntp.org");
  struct tm t;
  return getLocalTime(&t, 10000) && timeIsValid();
}

bool isNight(const struct tm& t) {
  return t.tm_hour >= NIGHT_START_HOUR || t.tm_hour < NIGHT_END_HOUR;
}

long secondsUntilMorning(const struct tm& t) {
  long now = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
  long target = NIGHT_END_HOUR * 3600L;
  long diff = target - now;
  if (diff <= 0) diff += 86400L;
  return diff;
}

// ---------- Sleep ----------

void goToSleep(uint64_t seconds) {
  Serial.printf("Deep sleep for %llu seconds\n", (unsigned long long)seconds);
  Serial.flush();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(100);
  esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  esp_deep_sleep_start();
}

void sleepUntilMorning() {
  time_t t = time(nullptr);
  struct tm local;
  localtime_r(&t, &local);
  long secs = secondsUntilMorning(local);
  Serial.printf("NIGHT MODE (%02d:%02d), sleeping %ld s until %02d:00\n",
                local.tm_hour, local.tm_min, secs, NIGHT_END_HOUR);
  blinkPattern(2, 300);
  delay(500);
  blinkPattern(2, 300);
  goToSleep(secs);
}

// ---------- Measurement ----------

float readVoltage() {
  long sum = 0;
  const int samples = 32;
  for (int i = 0; i < samples; i++) {
    sum += analogRead(ADC_PIN);
    delay(2);
  }
  float averageADC = sum / (float)samples;
  float voltageAtPin = (averageADC / ADC_MAX) * ADC_REFERENCE;
  float voltage = voltageAtPin * SCALING;
  if (voltage > MAX_INPUT_VOLTAGE) voltage = MAX_INPUT_VOLTAGE;
  return voltage;
}

// ---------- WiFi and server ----------

bool connectWiFi() {
  Serial.print("Connecting to WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED &&
         millis() - start < (unsigned long)WIFI_TIMEOUT_SECONDS * 1000UL) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nWiFi connected, IP: ");
    Serial.println(WiFi.localIP());
    blinkPattern(3, 80);
    return true;
  }
  Serial.println("\nWiFi failed");
  digitalWrite(LED_PIN, LOW);
  return false;
}

String serverBaseUrl() {
  return "http://" + String(SERVER_HOST) + ":" + String(SERVER_PORT);
}

bool checkServerAvailability() {
  if (WiFi.status() != WL_CONNECTED) return false;
  HTTPClient http;
  http.begin(serverBaseUrl() + "/api/health.php");
  http.setTimeout(3000);
  int code = http.GET();
  http.end();
  return code == 200;
}

// Returns the HTTP status code, or -1 if there is no WiFi.
// ts = 0 means "time unknown": no timestamp is sent and the server uses its own clock.
int sendReading(float voltage, int rssi, time_t ts) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  String url = serverBaseUrl() + "/update.php";
  url += "?device=" + String(DEVICE_ID);
  url += "&voltage=" + String(voltage, 2);
  url += "&rssi=" + String(rssi);
  url += "&ip=" + WiFi.localIP().toString();
  if (ts > 0) url += "&timestamp=" + String((unsigned long)ts);

  HTTPClient http;
  http.begin(url);
  http.setTimeout(5000);
  digitalWrite(LED_PIN, HIGH);
  int code = http.GET();
  digitalWrite(LED_PIN, LOW);
  http.end();
  Serial.printf("Sent %s %.2f V (ts %lu) -> HTTP %d\n",
                DEVICE_ID, voltage, (unsigned long)ts, code);
  return code;
}

// ---------- Offline storage ----------

void initSPIFFS() {
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS mount failed");
    for (int i = 0; i < 3; i++) {
      blinkPattern(3, 100);
      delay(500);
    }
  }
}

void storeOfflineReading(float voltage, time_t ts) {
  if (SPIFFS.exists(OFFLINE_FILE)) {
    File f = SPIFFS.open(OFFLINE_FILE, FILE_READ);
    size_t size = f ? f.size() : 0;
    if (f) f.close();
    if (size > MAX_OFFLINE_BYTES) {
      Serial.println("Offline file is full, reading dropped");
      return;
    }
  }
  File file = SPIFFS.open(OFFLINE_FILE, FILE_APPEND);
  if (!file) file = SPIFFS.open(OFFLINE_FILE, FILE_WRITE);
  if (!file) return;
  file.printf("%lu,%.2f\n", (unsigned long)ts, voltage);
  file.close();
  Serial.printf("Stored offline: %.2f V (ts %lu)\n", voltage, (unsigned long)ts);
}

// Sends up to MAX_FLUSH_PER_WAKE stored readings, keeps the rest for the next wake-up.
void flushOfflineReadings() {
  if (!SPIFFS.exists(OFFLINE_FILE)) return;
  File in = SPIFFS.open(OFFLINE_FILE, FILE_READ);
  if (!in) return;
  File out = SPIFFS.open(TEMP_FILE, FILE_WRITE);
  if (!out) {
    in.close();
    return;
  }

  int sent = 0;
  int kept = 0;
  bool stop = false;

  while (in.available()) {
    String line = in.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    if (!stop && sent < MAX_FLUSH_PER_WAKE) {
      int comma = line.indexOf(',');
      if (comma <= 0) continue;   // malformed line, drop it
      time_t ts = (time_t)strtoul(line.substring(0, comma).c_str(), nullptr, 10);
      if (ts < VALID_TIME) ts = 0;   // also covers lines written by older versions (millis)
      float voltage = line.substring(comma + 1).toFloat();

      int code = sendReading(voltage, 0, ts);
      // 200 = stored by the server, 400 = rejected as invalid (do not retry)
      if (code == 200 || code == 400) {
        sent++;
        delay(100);
        continue;
      }
      stop = true;   // server not reachable: keep this line and all the rest
    }
    out.println(line);
    kept++;
  }

  in.close();
  out.close();
  SPIFFS.remove(OFFLINE_FILE);
  if (kept > 0) {
    SPIFFS.rename(TEMP_FILE, OFFLINE_FILE);
  } else {
    SPIFFS.remove(TEMP_FILE);
  }
  if (sent > 0) Serial.printf("Sent %d offline readings, %d left\n", sent, kept);
}

// ---------- Main ----------

void setup() {
  Serial.begin(115200);
  delay(SERIAL_WAIT_MS);
  Serial.printf("\nESP32-S2 PV monitor, device %s\n", DEVICE_ID);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  setTimezone();
  initSPIFFS();
  analogSetPinAttenuation(ADC_PIN, ADC_0db);
  analogReadResolution(12);
  delay(100);

  // 1. If the clock is already valid, decide about night mode without WiFi.
  if (timeIsValid()) {
    time_t t = time(nullptr);
    struct tm local;
    localtime_r(&t, &local);
    if (isNight(local)) sleepUntilMorning();
  }

  // 2. Measure before the radio starts.
  float voltage = readVoltage();
  Serial.printf("Voltage: %.2f V\n", voltage);

  // 3. Connect and sync the clock. On the first boot, or after a power loss,
  //    this is where the node learns the time.
  bool wifiOk = connectWiFi();
  if (wifiOk) {
    if (syncTime()) {
      time_t t = time(nullptr);
      struct tm local;
      localtime_r(&t, &local);
      if (isNight(local)) sleepUntilMorning();
    } else {
      Serial.println("NTP sync failed");
    }
  }

  // 4. Send. Stored readings first, so the newest one is the last the server sees.
  time_t ts = timeIsValid() ? time(nullptr) : 0;
  bool sent = false;
  if (wifiOk && checkServerAvailability()) {
    flushOfflineReadings();
    sent = (sendReading(voltage, WiFi.RSSI(), ts) == 200);
    if (sent) blinkPattern(1, 50);
  }
  if (!sent) {
    storeOfflineReading(voltage, ts);
    blinkPattern(4, 200);
  }

  goToSleep(SLEEP_SECONDS);
}

void loop() {}
