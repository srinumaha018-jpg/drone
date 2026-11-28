#pragma once
#include <pgmspace.h>

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>ESP32 Drone Mission Control</title>
  <style>
    :root { --bg:#070b14; --card:#101726; --border:#1e293b; --text:#f1f5f9; --muted:#94a3b8; --accent:#38bdf8; --ok:#22c55e; --warn:#f59e0b; --err:#ef4444; }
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
