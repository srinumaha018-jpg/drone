import express from 'express';
import cors from 'cors';
import path from 'path';
import fs from 'fs';
import { fileURLToPath } from 'url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

const app = express();
const PORT = process.env.PORT || 5000;
const API_KEY = process.env.TELEMETRY_API_KEY || '';
const MAX_HISTORY = 60;
const BATTERY_WARNING_VOLTS = 11.6;

app.use(cors());
app.use(express.json());

let controlState = {
  manual_led: false,
  ldr_auto: true,
};

let latestTelemetry = {
  altitude_cm: 0,
  altitude_ft: 0,
  valid: false,
  battery_v: 12.4,
  burn_rate_v_min: 0.08,
  est_flight_min: 10.0,
  low_battery: false,
  ldr_raw: 2800,
  ldr_dark: false,
  ldr_auto: true,
  led_relay: false,
  manual_led: false,
  fire_detected: false,
  buzzer_on: false,
  red_led: false,
  green_led: true,
  mq_raw: 320,
  rssi: 0,
  ip_address: '0.0.0.0',
  device_id: 'esp32-drone-1',
  uptime_ms: 0,
  received_at: null,
};

const telemetryHistory = [];

function checkApiKey(req, res, next) {
  if (!API_KEY) return next();
  const provided = req.header('x-api-key');
  if (provided !== API_KEY) {
    return res.status(401).json({ error: 'Unauthorized: invalid x-api-key' });
  }
  next();
}

function computeFlightEstimate(batteryV, providedRate) {
  if (batteryV <= BATTERY_WARNING_VOLTS) return 0;
  const remaining = batteryV - BATTERY_WARNING_VOLTS;
  const rate = providedRate && providedRate > 0.01 ? providedRate : 0.08;
  return Number(Math.min(99.9, remaining / rate).toFixed(1));
}

app.get('/api/health', (_req, res) => {
  res.json({ ok: true, service: 'dron-mission-control', uptime_s: Math.floor(process.uptime()) });
});

app.post('/api/telemetry', checkApiKey, (req, res) => {
  const body = req.body || {};
  const altitudeCm = typeof body.altitude_cm === 'number' && !Number.isNaN(body.altitude_cm)
    ? Math.max(0, body.altitude_cm)
    : 0;
  const valid = body.valid !== undefined ? Boolean(body.valid) : true;
  const batteryV = typeof body.battery_v === 'number' ? Number(body.battery_v.toFixed(2)) : latestTelemetry.battery_v;
  const burnRate = typeof body.burn_rate_v_min === 'number' ? Number(body.burn_rate_v_min.toFixed(3)) : latestTelemetry.burn_rate_v_min;
  const estFlightMin = typeof body.est_flight_min === 'number'
    ? Number(body.est_flight_min.toFixed(1))
    : computeFlightEstimate(batteryV, burnRate);
  const lowBattery = batteryV <= BATTERY_WARNING_VOLTS || Boolean(body.low_battery);

  const ldrRaw = typeof body.ldr_raw === 'number' ? Math.round(body.ldr_raw) : latestTelemetry.ldr_raw;
  const ldrDark = body.ldr_dark !== undefined ? Boolean(body.ldr_dark) : ldrRaw < 1500;
  const ldrAuto = body.ldr_auto !== undefined ? Boolean(body.ldr_auto) : controlState.ldr_auto;
  const manualLed = body.manual_led !== undefined ? Boolean(body.manual_led) : controlState.manual_led;
  const ledRelay = body.led_relay !== undefined ? Boolean(body.led_relay) : (ldrAuto ? (ldrDark || manualLed) : manualLed);

  const fireDetected = Boolean(body.fire_detected);
  const buzzerOn = body.buzzer_on !== undefined ? Boolean(body.buzzer_on) : fireDetected;
  const redLed = body.red_led !== undefined ? Boolean(body.red_led) : fireDetected;
  const greenLed = body.green_led !== undefined ? Boolean(body.green_led) : !fireDetected;

  const entry = {
    altitude_cm: Number(altitudeCm.toFixed(2)),
    altitude_ft: Number((altitudeCm / 30.48).toFixed(3)),
    valid,
    battery_v: batteryV,
    burn_rate_v_min: burnRate,
    est_flight_min: estFlightMin,
    low_battery: lowBattery,
    ldr_raw: ldrRaw,
    ldr_dark: ldrDark,
    ldr_auto: ldrAuto,
    led_relay: ledRelay,
    manual_led: manualLed,
    fire_detected: fireDetected,
    buzzer_on: buzzerOn,
    red_led: redLed,
    green_led: greenLed,
    mq_raw: typeof body.mq_raw === 'number' ? Math.round(body.mq_raw) : latestTelemetry.mq_raw,
    rssi: Number(body.rssi) || 0,
    ip_address: body.ip_address ? String(body.ip_address) : latestTelemetry.ip_address,
    device_id: body.device_id ? String(body.device_id) : 'esp32-drone-1',
    uptime_ms: Number(body.uptime_ms) || 0,
    received_at: new Date().toISOString(),
  };

  latestTelemetry = entry;
  telemetryHistory.push(entry);
  if (telemetryHistory.length > MAX_HISTORY) {
    telemetryHistory.shift();
  }

  res.status(201).json(entry);
});

app.get('/api/telemetry/latest', (_req, res) => {
  const isOnline =
    latestTelemetry.received_at !== null &&
    Date.now() - new Date(latestTelemetry.received_at).getTime() < 10000;

  res.json({
    ...latestTelemetry,
    manual_led: controlState.manual_led,
    ldr_auto: controlState.ldr_auto,
    led_relay: controlState.ldr_auto
      ? (latestTelemetry.ldr_dark || controlState.manual_led)
      : controlState.manual_led,
    online: isOnline,
  });
});

app.get('/api/telemetry/history', (_req, res) => {
  res.json({ items: telemetryHistory });
});

app.get('/api/control', (_req, res) => {
  res.json(controlState);
});

app.post('/api/control', (req, res) => {
  const { manual_led, ldr_auto } = req.body || {};
  if (typeof manual_led === 'boolean') controlState.manual_led = manual_led;
  if (typeof ldr_auto === 'boolean') controlState.ldr_auto = ldr_auto;

  latestTelemetry.manual_led = controlState.manual_led;
  latestTelemetry.ldr_auto = controlState.ldr_auto;
  latestTelemetry.led_relay = controlState.ldr_auto
    ? (latestTelemetry.ldr_dark || controlState.manual_led)
    : controlState.manual_led;

  res.json({
    ...controlState,
    led_relay: latestTelemetry.led_relay,
  });
});

const clientDistPath = path.resolve(__dirname, '../client/dist');
if (fs.existsSync(clientDistPath)) {
  app.use(express.static(clientDistPath));
  app.get('*', (_req, res) => {
    res.sendFile(path.join(clientDistPath, 'index.html'));
  });
}

app.listen(PORT, () => {
  console.log(`DRON server listening on port ${PORT}`);
});
