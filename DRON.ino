#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include "config.h"
#include "web_page.h"

WebServer server(80);
unsigned long lastWifiCheckMs = 0;
unsigned long lastCloudPushMs = 0;
unsigned long lastVoltageSampleMs = 0;

// Control states
bool ldrAutoEnabled = true;
bool manualLedOn = false;
bool actualRelayOn = false;

// Voltage & burn-rate estimation
float smoothedVoltage = 12.4f;
float prevVoltage = 12.4f;
float burnRateVoltsPerMin = 0.0f;  // Positive means voltage is dropping

void setRelay(bool on) {
  actualRelayOn = on;
  int level = RELAY_ACTIVE_HIGH ? (on ? HIGH : LOW) : (on ? LOW : HIGH);
  digitalWrite(LED_RELAY_PIN, level);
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
    if (i + 1 < SAMPLE_COUNT) delay(15);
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

void updateVoltageAndBurnRate() {
  float v = readBatteryVoltage();
  smoothedVoltage = smoothedVoltage * 0.8f + v * 0.2f;

  unsigned long now = millis();
  if (now - lastVoltageSampleMs >= 5000) {
    float dtMin = (now - lastVoltageSampleMs) / 60000.0f;
    float dv = prevVoltage - smoothedVoltage;  // positive when discharging
    if (dtMin > 0.0f) {
      float instantRate = dv / dtMin;
      burnRateVoltsPerMin = burnRateVoltsPerMin * 0.7f + max(0.0f, instantRate) * 0.3f;
    }
    prevVoltage = smoothedVoltage;
    lastVoltageSampleMs = now;
  }
}

float estimateFlightTimeMinutes() {
  if (smoothedVoltage <= BATTERY_WARNING_VOLTS) return 0.0f;
  float remainingVolts = smoothedVoltage - BATTERY_WARNING_VOLTS;
  if (burnRateVoltsPerMin < 0.01f) {
    // Fallback nominal burn rate (~0.08 V/min) when hovering/idle before drop is measured
    return remainingVolts / 0.08f;
  }
  return min(99.9f, remainingVolts / burnRateVoltsPerMin);
}

bool isFireDetected() {
  int val = digitalRead(FIRE_SENSOR_PIN);
  return FIRE_ACTIVE_LOW ? (val == LOW) : (val == HIGH);
}

int readLdrRaw() {
  return analogRead(LDR_PIN);
}

int readMqRaw() {
  return analogRead(MQ_SENSOR_PIN);
}

void updateActuators(bool fireDetected, int ldrRaw) {
  // 1. LED Relay logic: LDR auto or manual toggle
  if (ldrAutoEnabled) {
    bool isDark = (ldrRaw < LDR_DARK_THRESHOLD);
    setRelay(isDark || manualLedOn);
  } else {
    setRelay(manualLedOn);
  }

  // 2. Fire/Heat Alert: Buzzer + Red/Green LEDs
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

  int ldrRaw = readLdrRaw();
  int mqRaw = readMqRaw();
  bool fire = isFireDetected();
  bool lowBatt = (smoothedVoltage <= BATTERY_WARNING_VOLTS);
  float estMin = estimateFlightTimeMinutes();
  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";

  snprintf(
    buf,
    len,
    "{\"altitude_cm\":%.2f,\"altitude_ft\":%.3f,\"valid\":%s,"
    "\"battery_v\":%.2f,\"burn_rate_v_min\":%.3f,\"est_flight_min\":%.1f,\"low_battery\":%s,"
    "\"ldr_raw\":%d,\"ldr_dark\":%s,\"ldr_auto\":%s,\"led_relay\":%s,\"manual_led\":%s,"
    "\"fire_detected\":%s,\"buzzer_on\":%s,\"red_led\":%s,\"green_led\":%s,"
    "\"mq_raw\":%d,\"rssi\":%d,\"ip_address\":\"%s\",\"device_id\":\"%s\",\"uptime_ms\":%lu}",
    cm, ft, altValid ? "true" : "false",
    smoothedVoltage, burnRateVoltsPerMin, estMin, lowBatt ? "true" : "false",
    ldrRaw, (ldrRaw < LDR_DARK_THRESHOLD) ? "true" : "false", ldrAutoEnabled ? "true" : "false",
    actualRelayOn ? "true" : "false", manualLedOn ? "true" : "false",
    fire ? "true" : "false", fire ? "true" : "false", fire ? "true" : "false", fire ? "false" : "true",
    mqRaw, WiFi.RSSI(), ipStr.c_str(), DEVICE_ID, millis()
  );
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleTelemetryApi() {
  char json[640];
  buildTelemetryJson(json, sizeof(json));
  server.send(200, "application/json", json);
}

void handleControlApi() {
  if (server.hasArg("led")) {
    manualLedOn = (server.arg("led") == "1" || server.arg("led") == "true");
  }
  if (server.hasArg("ldr_auto")) {
    ldrAutoEnabled = (server.arg("ldr_auto") == "1" || server.arg("ldr_auto") == "true");
  }
  updateActuators(isFireDetected(), readLdrRaw());

  char json[128];
  snprintf(json, sizeof(json),
    "{\"manual_led\":%s,\"ldr_auto\":%s,\"led_relay\":%s}",
    manualLedOn ? "true" : "false",
    ldrAutoEnabled ? "true" : "false",
    actualRelayOn ? "true" : "false");
  server.send(200, "application/json", json);
}

void pushTelemetryToBackend() {
  if (strlen(BACKEND_BASE_URL) == 0 || WiFi.status() != WL_CONNECTED) return;

  char json[640];
  buildTelemetryJson(json, sizeof(json));

  HTTPClient http;
  String url = String(BACKEND_BASE_URL) + "/api/telemetry";
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  if (strlen(BACKEND_API_KEY) > 0) {
    http.addHeader("x-api-key", BACKEND_API_KEY);
  }
  int code = http.POST(json);
  http.end();

  // Sync control state from cloud backend if available
  if (code >= 200 && code < 300) {
    HTTPClient ctrlHttp;
    ctrlHttp.begin(String(BACKEND_BASE_URL) + "/api/control");
    int ctrlCode = ctrlHttp.GET();
    if (ctrlCode == 200) {
      String body = ctrlHttp.getString();
      if (body.indexOf("\"manual_led\":true") >= 0) manualLedOn = true;
      else if (body.indexOf("\"manual_led\":false") >= 0) manualLedOn = false;
      if (body.indexOf("\"ldr_auto\":true") >= 0) ldrAutoEnabled = true;
      else if (body.indexOf("\"ldr_auto\":false") >= 0) ldrAutoEnabled = false;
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

  pinMode(LED_RELAY_PIN, OUTPUT);
  pinMode(FIRE_SENSOR_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);

  setRelay(false);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(GREEN_LED_PIN, HIGH);

  smoothedVoltage = readBatteryVoltage();
  prevVoltage = smoothedVoltage;
  lastVoltageSampleMs = millis();

  connectWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/telemetry", HTTP_GET, handleTelemetryApi);
  server.on("/api/altitude", HTTP_GET, handleTelemetryApi);
  server.on("/api/control", HTTP_POST, handleControlApi);
  server.on("/api/control", HTTP_GET, handleControlApi);
  server.begin();
  Serial.println("HTTP server started.");
}

void loop() {
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiCheckMs > 10000) {
    lastWifiCheckMs = millis();
    Serial.println("Wi-Fi disconnected, reconnecting...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  updateVoltageAndBurnRate();
  updateActuators(isFireDetected(), readLdrRaw());

  server.handleClient();

  if (millis() - lastCloudPushMs >= CLOUD_PUSH_INTERVAL_MS) {
    lastCloudPushMs = millis();
    pushTelemetryToBackend();
  }
}
