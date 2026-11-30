#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include "config.h"
#include "web_page.h"

WebServer server(80);
unsigned long lastWifiCheckMs = 0;
unsigned long lastCloudPushMs = 0;

// Sensor enable toggles (ONLY ONE switch per sensor)
bool heatSensorEnabled = true;
bool ldrSensorEnabled = false;

// Two-channel relay states
bool relay1On = false;
bool relay2On = false;
bool relay1Manual = false;
bool relay2Manual = false;

float smoothedVoltage = 0.0f;
bool voltageInitialized = false;

void setRelayPin(int pin, bool on) {
  int level = RELAY_ACTIVE_HIGH ? (on ? HIGH : LOW) : (on ? LOW : HIGH);
  digitalWrite(pin, level);
}

float measureAltitudeCm() {
  float sum = 0.0f;
  int validSamples = 0;

  for (int i = 0; i < SAMPLE_COUNT; i++) {
    digitalWrite(TRIG_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);

    unsigned long duration = pulseIn(ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
    if (duration > 0) {
      float cm = (duration * 0.0343f) / 2.0f;
      if (cm <= MAX_DISTANCE_CM) {
        sum += cm;
        validSamples++;
      }
    }
    if (i + 1 < SAMPLE_COUNT) delay(30);
  }

  return validSamples == 0 ? -1.0f : (sum / validSamples);
}

float readBatteryVoltage() {
  long rawSum = 0;
  for (int i = 0; i < 8; i++) {
    rawSum += analogRead(VOLTAGE_PIN);
    delay(2);
  }
  float adcAvg = rawSum / 8.0f;
  float vOut = (adcAvg / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
  return vOut * VOLTAGE_DIVIDER_RATIO;
}

float readBatteryCurrent(bool &validOut) {
  if (!HAS_CURRENT_SENSOR) {
    validOut = false;
    return 0.0f;
  }
  long rawSum = 0;
  for (int i = 0; i < 8; i++) {
    rawSum += analogRead(CURRENT_PIN);
    delay(2);
  }
  float vOut = ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
  float amps = fabs((vOut - CURRENT_ZERO_V) / CURRENT_V_PER_AMP);
  validOut = true;
  return amps;
}

float readTemperatureC(bool &validOut) {
  if (!HAS_TEMP_SENSOR) {
    validOut = false;
    return 0.0f;
  }
  long rawSum = 0;
  for (int i = 0; i < 8; i++) {
    rawSum += analogRead(TEMP_PIN);
    delay(2);
  }
  float vOut = ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE;
  validOut = true;
  return vOut * 100.0f; // LM35: 10mV/°C
}

bool readRawFirePin() {
  int val = digitalRead(FIRE_SENSOR_PIN);
  return FIRE_ACTIVE_LOW ? (val == LOW) : (val == HIGH);
}

void updateActuators(bool fireDetected, int ldrRaw) {
  // Relay 1: Automatic when LDR sensor is ON, Manual when LDR sensor is OFF
  if (ldrSensorEnabled) {
    relay1On = (ldrRaw > 20 && ldrRaw < LDR_DARK_THRESHOLD);
  } else {
    relay1On = relay1Manual;
  }
  setRelayPin(RELAY_1_PIN, relay1On);
  // Relay 2: Fire emergency or manual bulb toggle
  relay2On = fireDetected || relay2Manual;
  setRelayPin(RELAY_2_PIN, relay2On);

  // Physical buzzer & status LEDs
  if (fireDetected) {
    digitalWrite(BUZZER_PIN, HIGH);
    digitalWrite(RED_LED_PIN, HIGH);
    digitalWrite(GREEN_LED_PIN, LOW);
  } else {
    digitalWrite(BUZZER_PIN, LOW);
    digitalWrite(RED_LED_PIN, LOW);
    digitalWrite(GREEN_LED_PIN, HIGH);
  }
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

  bool rawFire = heatSensorEnabled && (readRawFirePin() || (tempValid && tempC >= TEMP_THRESHOLD_C));
  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";

  char tempStr[16];
  if (tempValid) snprintf(tempStr, sizeof(tempStr), "%.2f", tempC);
  else snprintf(tempStr, sizeof(tempStr), "null");

  char currStr[16];
  if (currentValid) snprintf(currStr, sizeof(currStr), "%.2f", currentA);
  else snprintf(currStr, sizeof(currStr), "null");

  snprintf(
    buf,
    len,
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
    heatSensorEnabled ? "true" : "false", rawFire ? "true" : "false",
    ldrSensorEnabled ? "true" : "false", ldrRaw, (ldrRaw < LDR_DARK_THRESHOLD) ? "true" : "false",
    relay1On ? "true" : "false", relay2On ? "true" : "false",
    rawFire ? "true" : "false", rawFire ? "true" : "false", rawFire ? "false" : "true",
    mqRaw, WiFi.RSSI(), ipStr.c_str(), DEVICE_ID, millis()
  );
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleTelemetryApi() {
  char json[720];
  buildTelemetryJson(json, sizeof(json));
  server.send(200, "application/json", json);
}

void handleControlApi() {
  if (server.hasArg("heat_sensor_enabled")) {
    heatSensorEnabled = (server.arg("heat_sensor_enabled") == "1" || server.arg("heat_sensor_enabled") == "true");
  }
  if (server.hasArg("ldr_sensor_enabled")) {
    ldrSensorEnabled = (server.arg("ldr_sensor_enabled") == "1" || server.arg("ldr_sensor_enabled") == "true");
  }

  bool tempValid = false;
  float tempC = readTemperatureC(tempValid);
  bool fire = heatSensorEnabled && (readRawFirePin() || (tempValid && tempC >= TEMP_THRESHOLD_C));
  updateActuators(fire, analogRead(LDR_PIN));

  char json[160];
  snprintf(json, sizeof(json),
    "{\"heat_sensor_enabled\":%s,\"ldr_sensor_enabled\":%s,\"relay_1\":%s,\"relay_2\":%s}",
    heatSensorEnabled ? "true" : "false",
    ldrSensorEnabled ? "true" : "false",
    relay1On ? "true" : "false",
    relay2On ? "true" : "false");
  server.send(200, "application/json", json);
}

void pushTelemetryToBackend() {
  if (strlen(BACKEND_BASE_URL) == 0 || WiFi.status() != WL_CONNECTED) return;

  char json[720];
  buildTelemetryJson(json, sizeof(json));

  HTTPClient http;
  http.begin(String(BACKEND_BASE_URL) + "/api/telemetry");
  http.addHeader("Content-Type", "application/json");
  if (strlen(BACKEND_API_KEY) > 0) {
    http.addHeader("x-api-key", BACKEND_API_KEY);
  }
  int code = http.POST(json);
  http.end();

  if (code >= 200 && code < 300) {
    HTTPClient ctrlHttp;
    ctrlHttp.begin(String(BACKEND_BASE_URL) + "/api/control");
    if (ctrlHttp.GET() == 200) {
      String body = ctrlHttp.getString();
      if (body.indexOf("\"heat_sensor_enabled\":true") >= 0) heatSensorEnabled = true;
      else if (body.indexOf("\"heat_sensor_enabled\":false") >= 0) heatSensorEnabled = false;
      if (body.indexOf("\"ldr_sensor_enabled\":true") >= 0) ldrSensorEnabled = true;
      else if (body.indexOf("\"ldr_sensor_enabled\":false") >= 0) ldrSensorEnabled = false;
      if (body.indexOf("\"relay_1_manual\":true") >= 0) relay1Manual = true;
      else if (body.indexOf("\"relay_1_manual\":false") >= 0) relay1Manual = false;
      if (body.indexOf("\"relay_2_manual\":true") >= 0) relay2Manual = true;
      else if (body.indexOf("\"relay_2_manual\":false") >= 0) relay2Manual = false;
    }
    ctrlHttp.end();
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Connecting to Wi-Fi: ");
  Serial.println(WIFI_SSID);

  unsigned long startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Connected! ESP32 IP: http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Wi-Fi connection failed. Will retry in loop.");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  setRelayPin(RELAY_1_PIN, false);
  setRelayPin(RELAY_2_PIN, false);
  pinMode(RELAY_1_PIN, OUTPUT);
  pinMode(RELAY_2_PIN, OUTPUT);
  setRelayPin(RELAY_1_PIN, false);
  setRelayPin(RELAY_2_PIN, false);
  pinMode(FIRE_SENSOR_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);

  setRelayPin(RELAY_1_PIN, false);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(GREEN_LED_PIN, HIGH);

  smoothedVoltage = readBatteryVoltage();
  voltageInitialized = true;

  connectWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/telemetry", HTTP_GET, handleTelemetryApi);
  server.on("/api/control", HTTP_POST, handleControlApi);
  server.on("/api/control", HTTP_GET, handleControlApi);
  server.begin();
  Serial.println("HTTP server started.");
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

  if (millis() - lastCloudPushMs >= CLOUD_PUSH_INTERVAL_MS) {
    lastCloudPushMs = millis();
    pushTelemetryToBackend();
  }
}
