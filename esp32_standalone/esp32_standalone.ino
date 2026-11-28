#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>

// ---------------- Wi-Fi Credentials ----------------
const char* WIFI_SSID = "Nothing Phone (3a)_2505";
const char* WIFI_PASS = "praveen DSP";

// ---------------- Optional Render Backend ----------------
// Example: "https://dron-altitude-monitor.onrender.com" (leave "" for local only)
const char* BACKEND_BASE_URL = "";
const char* DEVICE_ID = "esp32-drone-1";

// ---------------- Pin Definitions ----------------
#define TRIG_PIN 5
#define ECHO_PIN 18
#define MAX_DISTANCE_CM 400.0f
#define ECHO_TIMEOUT_US 25000UL
#define SAMPLE_COUNT 3

#define VOLTAGE_PIN 34
#define VOLTAGE_DIVIDER_RATIO 5.0f
#define ADC_REF_VOLTAGE 3.3f
#define ADC_MAX_VALUE 4095.0f
#define BATTERY_WARNING_VOLTS 11.6f

#define LDR_PIN 35
#define LDR_DARK_THRESHOLD 1500
#define LED_RELAY_PIN 26
#define RELAY_ACTIVE_HIGH true

#define FIRE_SENSOR_PIN 27
#define FIRE_ACTIVE_LOW true
#define BUZZER_PIN 25
#define RED_LED_PIN 14
#define GREEN_LED_PIN 12

#define MQ_SENSOR_PIN 32

WebServer server(80);
unsigned long lastWifiCheckMs = 0;
unsigned long lastCloudPushMs = 0;
unsigned long lastVoltageSampleMs = 0;

bool ldrAutoEnabled = true;
bool manualLedOn = false;
bool actualRelayOn = false;

float smoothedVoltage = 12.4f;
float prevVoltage = 12.4f;
float burnRateVoltsPerMin = 0.0f;

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>ESP32 Drone Mission Control</title>
  <style>
    :root { --bg:#070b14; --card:#101726; --border:#1e293b; --text:#f1f5f9; --muted:#94a3b8; --accent:#38bdf8; --ok:#22c55e; --err:#ef4444; }
    * { box-sizing:border-box; margin:0; padding:0; }
    body { font-family:system-ui,-apple-system,sans-serif; background:var(--bg); color:var(--text); padding:18px; }
    .wrap { max-width:860px; margin:0 auto; }
    .top { display:flex; flex-wrap:wrap; justify-content:space-between; align-items:center; gap:10px; margin-bottom:16px; background:var(--card); border:1px solid var(--border); padding:14px 18px; border-radius:12px; }
    .pill { padding:5px 12px; border-radius:999px; font-size:0.82rem; font-weight:600; }
    .ok { background:rgba(34,197,94,.16); color:var(--ok); border:1px solid rgba(34,197,94,.4); }
    .err { background:rgba(239,68,68,.16); color:var(--err); border:1px solid rgba(239,68,68,.4); }
    .banner { padding:12px 16px; border-radius:10px; margin-bottom:14px; font-weight:700; display:none; }
    .banner.show { display:block; }
    .grid { display:grid; grid-template-columns:repeat(auto-fit,minmax(200px,1fr)); gap:12px; margin-bottom:14px; }
    .card { background:var(--card); border:1px solid var(--border); border-radius:12px; padding:16px; }
    .lbl { font-size:0.75rem; color:var(--muted); text-transform:uppercase; letter-spacing:.05em; margin-bottom:6px; }
    .val { font-size:1.9rem; font-weight:700; color:var(--accent); }
    .leds { display:flex; gap:14px; align-items:center; margin-top:8px; }
    .led { width:18px; height:18px; border-radius:50%; background:#1e293b; border:1px solid #334155; }
    .led.red.on { background:#ef4444; box-shadow:0 0 12px #ef4444; }
    .led.green.on { background:#22c55e; box-shadow:0 0 12px #22c55e; }
    .btn { padding:9px 14px; border-radius:8px; border:1px solid #334155; background:#1e293b; color:var(--text); cursor:pointer; font-weight:600; margin-right:8px; margin-top:8px; }
    .btn.active { background:#0284c7; border-color:#38bdf8; }
  </style>
</head>
<body>
  <div class="wrap">
    <div class="top">
      <div>
        <strong>DRON — ESP32 Local Control</strong>
        <div style="font-size:.82rem;color:#94a3b8">IP: <span id="ip">--</span> | RSSI: <span id="rssi">--</span> dBm</div>
      </div>
      <span id="status" class="pill err">Disconnected</span>
    </div>
    <div id="battWarn" class="banner err">LOW BATTERY WARNING (&le; 11.6V) — STOP FLIGHT IMMEDIATELY!</div>
    <div id="fireWarn" class="banner err">FIRE / HEAT DETECTED — BUZZER ACTIVE!</div>
    <div class="grid">
      <div class="card"><div class="lbl">Altitude (cm)</div><div class="val" id="cm">--</div></div>
      <div class="card"><div class="lbl">Altitude (ft)</div><div class="val" id="ft">--</div></div>
      <div class="card"><div class="lbl">Battery Voltage</div><div class="val" id="volt">--</div></div>
      <div class="card"><div class="lbl">Est. Flight Time</div><div class="val" id="ftime">--</div></div>
      <div class="card"><div class="lbl">MQ Air Quality</div><div class="val" id="mq">--</div></div>
      <div class="card">
        <div class="lbl">Fire &amp; Status LEDs</div>
        <div id="fireState">Safe</div>
        <div class="leds">
          <span>Red:</span><span id="redLed" class="led red"></span>
          <span>Green:</span><span id="greenLed" class="led green"></span>
        </div>
      </div>
    </div>
    <div class="card">
      <div class="lbl">Lighting &amp; LDR Controls</div>
      <div>Relay LEDs: <strong id="relayState">--</strong> | LDR Auto: <strong id="ldrAutoState">--</strong></div>
      <button id="btnLed" class="btn" onclick="toggleLed()">Toggle LEDs</button>
      <button id="btnLdr" class="btn" onclick="toggleLdr()">Toggle LDR Sensor</button>
    </div>
  </div>
  <script>
    let curLed = false, curLdr = true;
    async function poll() {
      try {
        const r = await fetch('/api/telemetry', { cache: 'no-store' });
        const d = await r.json();
        document.getElementById('status').textContent = 'Connected';
        document.getElementById('status').className = 'pill ok';
        document.getElementById('ip').textContent = d.ip_address;
        document.getElementById('rssi').textContent = d.rssi;
        document.getElementById('cm').textContent = d.valid ? d.altitude_cm.toFixed(1) + ' cm' : '--';
        document.getElementById('ft').textContent = d.valid ? d.altitude_ft.toFixed(2) + ' ft' : '--';
        document.getElementById('volt').textContent = d.battery_v.toFixed(2) + ' V';
        document.getElementById('ftime').textContent = d.est_flight_min.toFixed(1) + ' min';
        document.getElementById('mq').textContent = d.mq_raw;
        document.getElementById('battWarn').classList.toggle('show', d.low_battery);
        document.getElementById('fireWarn').classList.toggle('show', d.fire_detected);
        document.getElementById('fireState').textContent = d.fire_detected ? 'HEAT DETECTED!' : 'Safe';
        document.getElementById('redLed').classList.toggle('on', d.red_led);
        document.getElementById('greenLed').classList.toggle('on', d.green_led);
        curLed = d.manual_led; curLdr = d.ldr_auto;
        document.getElementById('relayState').textContent = d.led_relay ? 'ON' : 'OFF';
        document.getElementById('ldrAutoState').textContent = d.ldr_auto ? 'ON' : 'OFF';
        document.getElementById('btnLed').classList.toggle('active', d.manual_led);
        document.getElementById('btnLdr').classList.toggle('active', d.ldr_auto);
      } catch {
        document.getElementById('status').textContent = 'Disconnected';
        document.getElementById('status').className = 'pill err';
      }
    }
    async function toggleLed() { await fetch('/api/control?led=' + (curLed ? 0 : 1), { method: 'POST' }); poll(); }
    async function toggleLdr() { await fetch('/api/control?ldr_auto=' + (curLdr ? 0 : 1), { method: 'POST' }); poll(); }
    poll(); setInterval(poll, 400);
  </script>
</body>
</html>
)rawliteral";

void setRelay(bool on) {
  actualRelayOn = on;
  digitalWrite(LED_RELAY_PIN, RELAY_ACTIVE_HIGH ? (on ? HIGH : LOW) : (on ? LOW : HIGH));
}

float measureAltitudeCm() {
  float sum = 0.0f;
  int validSamples = 0;
  for (int i = 0; i < SAMPLE_COUNT; i++) {
    digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    unsigned long duration = pulseIn(ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
    if (duration > 0) {
      float cm = (duration * 0.0343f) / 2.0f;
      if (cm <= MAX_DISTANCE_CM) { sum += cm; validSamples++; }
    }
    if (i + 1 < SAMPLE_COUNT) delay(15);
  }
  return validSamples == 0 ? -1.0f : (sum / validSamples);
}

float readBatteryVoltage() {
  long rawSum = 0;
  for (int i = 0; i < 8; i++) { rawSum += analogRead(VOLTAGE_PIN); delay(2); }
  return ((rawSum / 8.0f) / ADC_MAX_VALUE) * ADC_REF_VOLTAGE * VOLTAGE_DIVIDER_RATIO;
}

void updateVoltageAndBurnRate() {
  smoothedVoltage = smoothedVoltage * 0.8f + readBatteryVoltage() * 0.2f;
  unsigned long now = millis();
  if (now - lastVoltageSampleMs >= 5000) {
    float dtMin = (now - lastVoltageSampleMs) / 60000.0f;
    float dv = prevVoltage - smoothedVoltage;
    if (dtMin > 0.0f) {
      burnRateVoltsPerMin = burnRateVoltsPerMin * 0.7f + max(0.0f, dv / dtMin) * 0.3f;
    }
    prevVoltage = smoothedVoltage;
    lastVoltageSampleMs = now;
  }
}

float estimateFlightTimeMinutes() {
  if (smoothedVoltage <= BATTERY_WARNING_VOLTS) return 0.0f;
  float rem = smoothedVoltage - BATTERY_WARNING_VOLTS;
  return burnRateVoltsPerMin < 0.01f ? (rem / 0.08f) : min(99.9f, rem / burnRateVoltsPerMin);
}

bool isFireDetected() {
  int val = digitalRead(FIRE_SENSOR_PIN);
  return FIRE_ACTIVE_LOW ? (val == LOW) : (val == HIGH);
}

void updateActuators(bool fireDetected, int ldrRaw) {
  if (ldrAutoEnabled) setRelay((ldrRaw < LDR_DARK_THRESHOLD) || manualLedOn);
  else setRelay(manualLedOn);

  digitalWrite(BUZZER_PIN, fireDetected ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, fireDetected ? HIGH : LOW);
  digitalWrite(GREEN_LED_PIN, fireDetected ? LOW : HIGH);
}

void buildTelemetryJson(char* buf, size_t len) {
  float cm = measureAltitudeCm();
  bool altValid = cm >= 0.0f;
  float ft = altValid ? (cm / 30.48f) : 0.0f;
  if (!altValid) cm = 0.0f;

  int ldrRaw = analogRead(LDR_PIN);
  int mqRaw = analogRead(MQ_SENSOR_PIN);
  bool fire = isFireDetected();
  bool lowBatt = (smoothedVoltage <= BATTERY_WARNING_VOLTS);
  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";

  snprintf(buf, len,
    "{\"altitude_cm\":%.2f,\"altitude_ft\":%.3f,\"valid\":%s,"
    "\"battery_v\":%.2f,\"burn_rate_v_min\":%.3f,\"est_flight_min\":%.1f,\"low_battery\":%s,"
    "\"ldr_raw\":%d,\"ldr_dark\":%s,\"ldr_auto\":%s,\"led_relay\":%s,\"manual_led\":%s,"
    "\"fire_detected\":%s,\"buzzer_on\":%s,\"red_led\":%s,\"green_led\":%s,"
    "\"mq_raw\":%d,\"rssi\":%d,\"ip_address\":\"%s\",\"device_id\":\"%s\",\"uptime_ms\":%lu}",
    cm, ft, altValid ? "true" : "false",
    smoothedVoltage, burnRateVoltsPerMin, estimateFlightTimeMinutes(), lowBatt ? "true" : "false",
    ldrRaw, (ldrRaw < LDR_DARK_THRESHOLD) ? "true" : "false", ldrAutoEnabled ? "true" : "false",
    actualRelayOn ? "true" : "false", manualLedOn ? "true" : "false",
    fire ? "true" : "false", fire ? "true" : "false", fire ? "true" : "false", fire ? "false" : "true",
    mqRaw, WiFi.RSSI(), ipStr.c_str(), DEVICE_ID, millis()
  );
}

void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }

void handleTelemetryApi() {
  char json[640];
  buildTelemetryJson(json, sizeof(json));
  server.send(200, "application/json", json);
}

void handleControlApi() {
  if (server.hasArg("led")) manualLedOn = (server.arg("led") == "1" || server.arg("led") == "true");
  if (server.hasArg("ldr_auto")) ldrAutoEnabled = (server.arg("ldr_auto") == "1" || server.arg("ldr_auto") == "true");
  updateActuators(isFireDetected(), analogRead(LDR_PIN));
  char json[128];
  snprintf(json, sizeof(json), "{\"manual_led\":%s,\"ldr_auto\":%s,\"led_relay\":%s}",
    manualLedOn ? "true" : "false", ldrAutoEnabled ? "true" : "false", actualRelayOn ? "true" : "false");
  server.send(200, "application/json", json);
}

void pushTelemetryToBackend() {
  if (strlen(BACKEND_BASE_URL) == 0 || WiFi.status() != WL_CONNECTED) return;
  char json[640];
  buildTelemetryJson(json, sizeof(json));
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
      if (body.indexOf("\"manual_led\":true") >= 0) manualLedOn = true;
      else if (body.indexOf("\"manual_led\":false") >= 0) manualLedOn = false;
      if (body.indexOf("\"ldr_auto\":true") >= 0) ldrAutoEnabled = true;
      else if (body.indexOf("\"ldr_auto\":false") >= 0) ldrAutoEnabled = false;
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
  server.on("/api/control", HTTP_POST, handleControlApi);
  server.on("/api/control", HTTP_GET, handleControlApi);
  server.begin();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiCheckMs > 10000) {
    lastWifiCheckMs = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
  updateVoltageAndBurnRate();
  updateActuators(isFireDetected(), analogRead(LDR_PIN));
  server.handleClient();
  if (millis() - lastCloudPushMs >= 1000) {
    lastCloudPushMs = millis();
    pushTelemetryToBackend();
  }
}
