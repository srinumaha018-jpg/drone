#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>

// ---------------- Wi-Fi Credentials ----------------
const char* WIFI_SSID = "Nothing Phone (3a)_2505";
const char* WIFI_PASS = "praveen DSP";

// ---------------- Render Backend ----------------
const char* BACKEND_BASE_URL = "https://drone-78an.onrender.com";
const char* DEVICE_ID = "esp32-drone-1";

// ---------------- Pin Definitions ----------------
#define TRIG_PIN 33
#define ECHO_PIN 32
#define MAX_DISTANCE_CM 400.0f
#define ECHO_TIMEOUT_US 30000UL
#define SAMPLE_COUNT 3

#define VOLTAGE_PIN 35
#define VOLTAGE_DIVIDER_RATIO 5.271f  // Calibrated: 12.27V measured -> 12.10V actual
#define ADC_REF_VOLTAGE 3.3f
#define ADC_MAX_VALUE 4095.0f

// Optional Current Sensor (set HAS_CURRENT_SENSOR true when wired)
#define HAS_CURRENT_SENSOR false
#define CURRENT_PIN 34
#define CURRENT_ZERO_V 1.65f
#define CURRENT_V_PER_AMP 0.066f

// Optional Analog Temperature Sensor (set HAS_TEMP_SENSOR true when wired)
#define HAS_TEMP_SENSOR false
#define TEMP_PIN 36
#define TEMP_THRESHOLD_C 55.0f

#define LDR_PIN 36                   // VP (GPIO 36, ADC1)
#define LDR_DARK_THRESHOLD 1500
#define RELAY_1_PIN 25
#define RELAY_2_PIN 13
#define RELAY_ACTIVE_HIGH false      // Most relay modules are active-LOW (LOW = ON, HIGH = OFF)

#define FIRE_SENSOR_PIN 26
#define FIRE_ACTIVE_LOW true
#define BUZZER_PIN 14
#define RED_LED_PIN 12
#define GREEN_LED_PIN 2

#define MQ_SENSOR_PIN 39             // VN (GPIO 39, ADC1)

WebServer server(80);
unsigned long lastWifiCheckMs = 0;
unsigned long lastCloudPushMs = 0;
unsigned long lastSerialPrintMs = 0;
unsigned long lastEchoDurationUs = 0;

bool heatSensorEnabled = true;
bool ldrSensorEnabled = false;
bool relay1On = false;
bool relay2On = false;
bool relay1Manual = false;
bool relay2Manual = false;
float smoothedVoltage = 0.0f;
bool voltageInitialized = false;

void setRelayPin(int pin, bool on) {
  digitalWrite(pin, RELAY_ACTIVE_HIGH ? (on ? HIGH : LOW) : (on ? LOW : HIGH));
}

float measureAltitudeCm() {
  float sum = 0.0f;
  int validSamples = 0;
  for (int i = 0; i < SAMPLE_COUNT; i++) {
    digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    unsigned long duration = pulseIn(ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
    lastEchoDurationUs = duration;
    if (duration > 0) {
      float cm = (duration * 0.0343f) / 2.0f;
      if (cm <= MAX_DISTANCE_CM) { sum += cm; validSamples++; }
    }
    if (i + 1 < SAMPLE_COUNT) delay(30);
  }
  return validSamples == 0 ? -1.0f : (sum / validSamples);
}

float readBatteryVoltage() {
  long rawSum = 0;
  for (int i = 0; i < 8; i++) { rawSum += analogRead(VOLTAGE_PIN); delay(2); }
  return ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE * VOLTAGE_DIVIDER_RATIO;
}

float readBatteryCurrent(bool &validOut) {
  if (!HAS_CURRENT_SENSOR) { validOut = false; return 0.0f; }
  long rawSum = 0;
  for (int i = 0; i < 8; i++) { rawSum += analogRead(CURRENT_PIN); delay(2); }
  float vOut = ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
  validOut = true;
  return fabs((vOut - CURRENT_ZERO_V) / CURRENT_V_PER_AMP);
}

float readTemperatureC(bool &validOut) {
  if (!HAS_TEMP_SENSOR) { validOut = false; return 0.0f; }
  long rawSum = 0;
  for (int i = 0; i < 8; i++) { rawSum += analogRead(TEMP_PIN); delay(2); }
  float vOut = ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
  validOut = true;
  return vOut * 100.0f;
}

bool readRawFirePin() {
  int val = digitalRead(FIRE_SENSOR_PIN);
  return FIRE_ACTIVE_LOW ? (val == LOW) : (val == HIGH);
}

void updateActuators(bool fireDetected, int ldrRaw) {
  bool isDark = (ldrRaw > 20 && ldrRaw < LDR_DARK_THRESHOLD);
  relay1On = ldrSensorEnabled ? isDark : relay1Manual;
  relay2On = fireDetected || relay2Manual;
  setRelayPin(RELAY_1_PIN, relay1On);
  setRelayPin(RELAY_2_PIN, relay2On);

  digitalWrite(BUZZER_PIN, fireDetected ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, fireDetected ? HIGH : LOW);
  digitalWrite(GREEN_LED_PIN, fireDetected ? LOW : HIGH);
}

void buildTelemetryJson(char* buf, size_t len) {
  float cm = measureAltitudeCm();
  bool altValid = cm >= 0.0f;
  float ft = altValid ? (cm / 30.48f) : 0.0f;
  if (!altValid) cm = 0.0f;

  bool currentValid = false;
  float currentA = readBatteryCurrent(currentValid);
  bool tempValid = false;
  float tempC = readTemperatureC(tempValid);

  int ldrRaw = analogRead(LDR_PIN);
  int mqRaw = analogRead(MQ_SENSOR_PIN);
  bool fire = heatSensorEnabled && (readRawFirePin() || (tempValid && tempC >= TEMP_THRESHOLD_C));
  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";

  char tempStr[16], currStr[16];
  if (tempValid) snprintf(tempStr, sizeof(tempStr), "%.2f", tempC); else snprintf(tempStr, sizeof(tempStr), "null");
  if (currentValid) snprintf(currStr, sizeof(currStr), "%.2f", currentA); else snprintf(currStr, sizeof(currStr), "null");

  snprintf(buf, len,
    "{\"altitude_cm\":%.2f,\"altitude_ft\":%.3f,\"valid\":%s,"
    "\"battery_v\":%.2f,\"current_a\":%s,\"current_valid\":%s,"
    "\"temperature_c\":%s,\"temp_threshold_c\":%.1f,"
    "\"heat_sensor_enabled\":%s,\"fire_detected\":%s,"
    "\"ldr_sensor_enabled\":%s,\"ldr_raw\":%d,\"ldr_dark\":%s,"
    "\"relay_1\":%s,\"relay_2\":%s,"
    "\"buzzer_on\":%s,\"red_led\":%s,\"green_led\":%s,"
    "\"mq_raw\":%d,\"rssi\":%d,\"ip_address\":\"%s\",\"device_id\":\"%s\",\"uptime_ms\":%lu}",
    cm, ft, altValid ? "true" : "false",
    smoothedVoltage, currStr, currentValid ? "true" : "false",
    tempStr, TEMP_THRESHOLD_C,
    heatSensorEnabled ? "true" : "false", fire ? "true" : "false",
    ldrSensorEnabled ? "true" : "false", ldrRaw, (ldrRaw < LDR_DARK_THRESHOLD) ? "true" : "false",
    relay1On ? "true" : "false", relay2On ? "true" : "false",
    fire ? "true" : "false", fire ? "true" : "false", fire ? "false" : "true",
    mqRaw, WiFi.RSSI(), ipStr.c_str(), DEVICE_ID, millis()
  );
}

void handleTelemetryApi() {
  char json[720];
  buildTelemetryJson(json, sizeof(json));
  server.send(200, "application/json", json);
}

void pushTelemetryToBackend() {
  if (strlen(BACKEND_BASE_URL) == 0 || WiFi.status() != WL_CONNECTED) return;
  char json[720];
  buildTelemetryJson(json, sizeof(json));
  Serial.println(json);
  HTTPClient http;
  http.begin(String(BACKEND_BASE_URL) + "/api/telemetry");
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(json);
  http.end();

  if (code >= 200 && code < 300) {
    HTTPClient ctrl;
    ctrl.begin(String(BACKEND_BASE_URL) + "/api/control");
    if (ctrl.GET() == 200) {
      String body = ctrl.getString();
      if (body.indexOf("\"heat_sensor_enabled\":true") >= 0) heatSensorEnabled = true;
      else if (body.indexOf("\"heat_sensor_enabled\":false") >= 0) heatSensorEnabled = false;
      if (body.indexOf("\"ldr_sensor_enabled\":true") >= 0) ldrSensorEnabled = true;
      else if (body.indexOf("\"ldr_sensor_enabled\":false") >= 0) ldrSensorEnabled = false;
      if (body.indexOf("\"relay_1_manual\":true") >= 0) relay1Manual = true;
      else if (body.indexOf("\"relay_1_manual\":false") >= 0) relay1Manual = false;
      if (body.indexOf("\"relay_2_manual\":true") >= 0) relay2Manual = true;
      else if (body.indexOf("\"relay_2_manual\":false") >= 0) relay2Manual = false;
    }
    ctrl.end();
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < 15000) { delay(500); Serial.print("."); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("ESP32 IP: http://");
    Serial.println(WiFi.localIP());
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG_PIN, OUTPUT); pinMode(ECHO_PIN, INPUT); digitalWrite(TRIG_PIN, LOW);
  setRelayPin(RELAY_1_PIN, false);
  setRelayPin(RELAY_2_PIN, false);
  pinMode(RELAY_1_PIN, OUTPUT);
  pinMode(RELAY_2_PIN, OUTPUT);
  setRelayPin(RELAY_1_PIN, false);
  setRelayPin(RELAY_2_PIN, false);
  pinMode(FIRE_SENSOR_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT); pinMode(RED_LED_PIN, OUTPUT); pinMode(GREEN_LED_PIN, OUTPUT);

  setRelayPin(RELAY_1_PIN, false);
  digitalWrite(BUZZER_PIN, LOW); digitalWrite(RED_LED_PIN, LOW); digitalWrite(GREEN_LED_PIN, HIGH);

  smoothedVoltage = readBatteryVoltage();
  voltageInitialized = true;
  connectWiFi();

  server.on("/api/telemetry", HTTP_GET, handleTelemetryApi);
  server.begin();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiCheckMs > 10000) {
    lastWifiCheckMs = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
  float v = readBatteryVoltage();
  smoothedVoltage = voltageInitialized ? (smoothedVoltage * 0.8f + v * 0.2f) : v;
  voltageInitialized = true;

  bool tempValid = false;
  float tempC = readTemperatureC(tempValid);
  bool fire = heatSensorEnabled && (readRawFirePin() || (tempValid && tempC >= TEMP_THRESHOLD_C));
  updateActuators(fire, analogRead(LDR_PIN));
  server.handleClient();

  if (millis() - lastSerialPrintMs >= 1000) {
    lastSerialPrintMs = millis();
    float cm = measureAltitudeCm();
    int ldrRaw = analogRead(LDR_PIN);
    int mqRaw = analogRead(MQ_SENSOR_PIN);
    Serial.printf(
      "[SENSORS] Echo: %lu us | Alt: %.1f cm | Volt: %.2f V | LDR(GPIO%d): %d | MQ(GPIO%d): %d | Fire: %s | Relay1: %s\n",
      lastEchoDurationUs, cm, smoothedVoltage, LDR_PIN, ldrRaw, MQ_SENSOR_PIN, mqRaw,
      fire ? "YES" : "NO", relay1On ? "ON" : "OFF"
    );
  }

  if (millis() - lastCloudPushMs >= 1000) {
    lastCloudPushMs = millis();
    pushTelemetryToBackend();
  }
}
