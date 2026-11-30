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
const STALE_TIMEOUT_MS = 10000;

const BATTERY_WARNING_VOLTS = 11.6;
const BATTERY_CRITICAL_VOLTS = 11.1;
const DEFAULT_TEMP_THRESHOLD_C = 55.0;

app.use(cors());
app.use(express.json());

// Only ONE switch for Heat Sensor and ONE switch for LDR Sensor, plus Relay bulb toggles
let controlState = {
  heat_sensor_enabled: true,
  ldr_sensor_enabled: false,
  relay_1_manual: false,
  relay_2_manual: false,
};

let settings = {
  battery_capacity_ah: 4.5, // Configurable 3S LiPo capacity (4500 mAh = 4.5 Ah)
  temp_threshold_c: DEFAULT_TEMP_THRESHOLD_C,
  low_flight_min_threshold: 3.0,
};

// Calibrated 3S LiPo (11.1V nominal, 12.6V max) Voltage -> SoC% curve
const LIPO_3S_CURVE = [
  [12.6, 100],
  [12.4, 90],
  [12.2, 75],
  [12.0, 55],
  [11.8, 35],
  [11.6, 20],
  [11.3, 12],
  [11.1, 6],
  [10.5, 0],
];

function voltageToSocPercent(v) {
  if (typeof v !== 'number' || Number.isNaN(v)) return null;
  if (v >= LIPO_3S_CURVE[0][0]) return 100;
  if (v <= LIPO_3S_CURVE[LIPO_3S_CURVE.length - 1][0]) return 0;

  for (let i = 0; i < LIPO_3S_CURVE.length - 1; i++) {
    const [vHigh, pHigh] = LIPO_3S_CURVE[i];
    const [vLow, pLow] = LIPO_3S_CURVE[i + 1];
    if (v <= vHigh && v >= vLow) {
      const ratio = (v - vLow) / (vHigh - vLow);
      return Number((pLow + ratio * (pHigh - pLow)).toFixed(1));
    }
  }
  return 0;
}

function getBatteryHealth(v) {
  if (typeof v !== 'number' || Number.isNaN(v)) return 'unknown';
  if (v <= BATTERY_CRITICAL_VOLTS) return 'critical';
  if (v <= BATTERY_WARNING_VOLTS) return 'warning';
  return 'normal';
}

function getAirQualityStatus(mqRaw) {
  if (typeof mqRaw !== 'number' || Number.isNaN(mqRaw)) return 'unknown';
  if (mqRaw < 600) return 'safe';
  if (mqRaw < 1400) return 'moderate';
  return 'poor';
}

let latestTelemetry = {
  has_data: false,
  altitude_cm: null,
  altitude_ft: null,
  valid: false,
  min_altitude_cm: null,
  max_altitude_cm: null,
  battery_v: null,
  battery_pct: null,
  battery_health: 'unknown',
  low_battery: false,
  critical_battery: false,
  current_a: null,
  current_valid: false,
  avg_current_a: null,
  remaining_capacity_ah: null,
  est_flight_min: null,
  low_flight_time: false,
  temperature_c: null,
  temp_threshold_c: settings.temp_threshold_c,
  high_temp_alert: false,
  heat_sensor_enabled: controlState.heat_sensor_enabled,
  fire_detected: false,
  ldr_sensor_enabled: controlState.ldr_sensor_enabled,
  ldr_raw: null,
  ldr_dark: false,
  relay_1: false,
  relay_2: false,
  buzzer_on: false,
  red_led: false,
  green_led: false,
  mq_raw: null,
  air_quality_status: 'unknown',
  rssi: null,
  ip_address: null,
  device_id: 'esp32-drone-1',
  uptime_ms: 0,
  received_at: null,
};

const telemetryHistory = [];
const validCurrentWindow = [];
let minAltitudeCm = null;
let maxAltitudeCm = null;

function checkApiKey(req, res, next) {
  if (!API_KEY) return next();
  if (req.header('x-api-key') !== API_KEY) {
    return res.status(401).json({ error: 'Unauthorized: invalid x-api-key' });
  }
  next();
}

app.get('/api/health', (_req, res) => {
  res.json({ ok: true, service: 'dron-mission-control', uptime_s: Math.floor(process.uptime()) });
});

app.post('/api/telemetry', checkApiKey, (req, res) => {
  const b = req.body || {};

  if (typeof b.battery_v !== 'number' || Number.isNaN(b.battery_v)) {
    return res.status(400).json({ error: 'battery_v must be a valid number' });
  }

  const batteryV = Number(Math.max(0, b.battery_v).toFixed(2));
  const batteryPct = voltageToSocPercent(batteryV);
  const batteryHealth = getBatteryHealth(batteryV);
  const lowBattery = batteryV <= BATTERY_WARNING_VOLTS;
  const criticalBattery = batteryV <= BATTERY_CRITICAL_VOLTS;

  // Current & dynamic flight-time calculation
  const currentValid =
    b.current_valid === true &&
    typeof b.current_a === 'number' &&
    !Number.isNaN(b.current_a) &&
    b.current_a > 0.05;
  const currentA = currentValid ? Number(b.current_a.toFixed(2)) : null;

  if (currentValid) {
    validCurrentWindow.push(currentA);
    if (validCurrentWindow.length > 12) validCurrentWindow.shift();
  }

  const avgCurrentA =
    validCurrentWindow.length > 0
      ? Number((validCurrentWindow.reduce((s, v) => s + v, 0) / validCurrentWindow.length).toFixed(2))
      : null;

  const remainingCapacityAh =
    batteryPct !== null
      ? Number(((settings.battery_capacity_ah * batteryPct) / 100).toFixed(3))
      : null;

  const estFlightMin =
    currentValid && avgCurrentA && avgCurrentA > 0.05 && remainingCapacityAh !== null
      ? Number(((remainingCapacityAh / avgCurrentA) * 60).toFixed(1))
      : null;

  const lowFlightTime = estFlightMin !== null && estFlightMin <= settings.low_flight_min_threshold;

  // Altitude
  const altValid = Boolean(b.valid) && typeof b.altitude_cm === 'number' && !Number.isNaN(b.altitude_cm);
  const altitudeCm = altValid ? Number(Math.max(0, b.altitude_cm).toFixed(2)) : null;
  const altitudeFt = altValid ? Number((altitudeCm / 30.48).toFixed(3)) : null;

  if (altValid) {
    minAltitudeCm = minAltitudeCm === null ? altitudeCm : Math.min(minAltitudeCm, altitudeCm);
    maxAltitudeCm = maxAltitudeCm === null ? altitudeCm : Math.max(maxAltitudeCm, altitudeCm);
  }

  // Temperature & Heat Sensor
  const tempValid = typeof b.temperature_c === 'number' && !Number.isNaN(b.temperature_c);
  const temperatureC = tempValid ? Number(b.temperature_c.toFixed(1)) : null;
  const heatEnabled = controlState.heat_sensor_enabled;
  const highTempAlert = heatEnabled && tempValid && temperatureC >= settings.temp_threshold_c;
  const fireDetected = heatEnabled && (Boolean(b.fire_detected) || highTempAlert);

  // LDR Sensor
  const ldrEnabled = controlState.ldr_sensor_enabled;
  const ldrRaw =
    ldrEnabled && typeof b.ldr_raw === 'number' && !Number.isNaN(b.ldr_raw)
      ? Math.round(b.ldr_raw)
      : null;
  const ldrDark = ldrEnabled && Boolean(b.ldr_dark);

  // MQ Air Quality
  const mqRaw = typeof b.mq_raw === 'number' && !Number.isNaN(b.mq_raw) ? Math.round(b.mq_raw) : null;
  const airQualityStatus = getAirQualityStatus(mqRaw);

  const entry = {
    has_data: true,
    altitude_cm: altitudeCm,
    altitude_ft: altitudeFt,
    valid: altValid,
    min_altitude_cm: minAltitudeCm,
    max_altitude_cm: maxAltitudeCm,
    battery_v: batteryV,
    battery_pct: batteryPct,
    battery_health: batteryHealth,
    low_battery: lowBattery,
    critical_battery: criticalBattery,
    current_a: currentA,
    current_valid: currentValid,
    avg_current_a: avgCurrentA,
    remaining_capacity_ah: remainingCapacityAh,
    est_flight_min: estFlightMin,
    low_flight_time: lowFlightTime,
    temperature_c: temperatureC,
    temp_threshold_c: settings.temp_threshold_c,
    high_temp_alert: highTempAlert,
    heat_sensor_enabled: heatEnabled,
    fire_detected: fireDetected,
    ldr_sensor_enabled: ldrEnabled,
    ldr_raw: ldrRaw,
    ldr_dark: ldrDark,
    relay_1: Boolean(b.relay_1),
    relay_2: Boolean(b.relay_2),
    buzzer_on: fireDetected,
    red_led: fireDetected,
    green_led: !fireDetected,
    mq_raw: mqRaw,
    air_quality_status: airQualityStatus,
    rssi: typeof b.rssi === 'number' ? b.rssi : null,
    ip_address: b.ip_address ? String(b.ip_address) : null,
    device_id: b.device_id ? String(b.device_id) : 'esp32-drone-1',
    uptime_ms: Number(b.uptime_ms) || 0,
    received_at: new Date().toISOString(),
  };

  latestTelemetry = entry;
  telemetryHistory.push({
    received_at: entry.received_at,
    battery_v: entry.battery_v,
    current_a: entry.current_a,
    est_flight_min: entry.est_flight_min,
    altitude_cm: entry.altitude_cm,
    temperature_c: entry.temperature_c,
    mq_raw: entry.mq_raw,
    ldr_raw: entry.ldr_raw,
  });
  if (telemetryHistory.length > MAX_HISTORY) telemetryHistory.shift();

  res.status(201).json(entry);
});

app.get('/api/telemetry/latest', (_req, res) => {
  const isOnline =
    latestTelemetry.received_at !== null &&
    Date.now() - new Date(latestTelemetry.received_at).getTime() < STALE_TIMEOUT_MS;

  res.json({
    ...latestTelemetry,
    heat_sensor_enabled: controlState.heat_sensor_enabled,
    ldr_sensor_enabled: controlState.ldr_sensor_enabled,
    relay_1_manual: controlState.relay_1_manual,
    relay_2_manual: controlState.relay_2_manual,
    relay_1: latestTelemetry.relay_1 || controlState.relay_1_manual,
    relay_2: latestTelemetry.relay_2 || controlState.relay_2_manual,
    settings,
    online: isOnline,
  });
});

app.get('/api/telemetry/history', (_req, res) => {
  res.json({ items: telemetryHistory });
});

app.get('/api/control', (_req, res) => {
  res.json({ ...controlState, ...settings });
});

app.post('/api/control', (req, res) => {
  const {
    heat_sensor_enabled,
    ldr_sensor_enabled,
    relay_1_manual,
    relay_2_manual,
    battery_capacity_ah,
    temp_threshold_c,
  } = req.body || {};

  if (typeof heat_sensor_enabled === 'boolean') {
    controlState.heat_sensor_enabled = heat_sensor_enabled;
    if (!heat_sensor_enabled) {
      latestTelemetry.fire_detected = false;
      latestTelemetry.high_temp_alert = false;
      latestTelemetry.buzzer_on = false;
      latestTelemetry.red_led = false;
      latestTelemetry.green_led = true;
    }
  }

  if (typeof ldr_sensor_enabled === 'boolean') {
    controlState.ldr_sensor_enabled = ldr_sensor_enabled;
  }

  if (typeof relay_1_manual === 'boolean') {
    controlState.relay_1_manual = relay_1_manual;
    latestTelemetry.relay_1 = relay_1_manual || (controlState.ldr_sensor_enabled && latestTelemetry.ldr_dark);
  }

  if (typeof relay_2_manual === 'boolean') {
    controlState.relay_2_manual = relay_2_manual;
    latestTelemetry.relay_2 = relay_2_manual || latestTelemetry.fire_detected;
  }

  if (typeof battery_capacity_ah === 'number' && battery_capacity_ah >= 0.2 && battery_capacity_ah <= 50) {
    settings.battery_capacity_ah = Number(battery_capacity_ah.toFixed(2));
  }

  if (typeof temp_threshold_c === 'number' && temp_threshold_c >= 20 && temp_threshold_c <= 150) {
    settings.temp_threshold_c = Number(temp_threshold_c.toFixed(1));
  }

  res.json({ ...controlState, ...settings });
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
