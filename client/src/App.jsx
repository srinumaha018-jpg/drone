import { useCallback, useEffect, useRef, useState } from 'react';
import TelemetryChart from './components/TelemetryChart.jsx';
import EmergencyPopup from './components/EmergencyPopup.jsx';

const INITIAL_TELEMETRY = {
  has_data: false,
  online: false,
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
  temp_threshold_c: 55.0,
  high_temp_alert: false,
  heat_sensor_enabled: true,
  fire_detected: false,
  ldr_sensor_enabled: true,
  ldr_raw: null,
  ldr_dark: false,
  relay_1: false,
  relay_2: false,
  relay_1_manual: false,
  relay_2_manual: false,
  buzzer_on: false,
  red_led: false,
  green_led: false,
  mq_raw: null,
  air_quality_status: 'unknown',
  rssi: null,
  ip_address: null,
  device_id: 'esp32-drone-1',
  received_at: null,
  settings: {
    battery_capacity_ah: 4.5,
    temp_threshold_c: 55.0,
    low_flight_min_threshold: 3.0,
  },
};

export default function App() {
  const [data, setData] = useState(INITIAL_TELEMETRY);
  const [history, setHistory] = useState([]);
  const [capacityInput, setCapacityInput] = useState('4.5');
  const [fetchError, setFetchError] = useState('');

  // Audio alarm state
  const [audioEnabled, setAudioEnabled] = useState(false);
  const [muted, setMuted] = useState(false);
  const audioCtxRef = useRef(null);

  // Emergency popup & history state
  const [popupQueue, setPopupQueue] = useState([]);
  const [alertHistory, setAlertHistory] = useState([]);
  const prevConditionsRef = useRef({
    fire: false,
    highTemp: false,
    lowBattery: false,
    poorAir: false,
    disconnected: false,
  });

  const unlockAudio = useCallback(() => {
    try {
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return;
      if (!audioCtxRef.current) audioCtxRef.current = new AudioCtx();
      if (audioCtxRef.current.state === 'suspended') {
        audioCtxRef.current.resume();
      }
      setAudioEnabled(true);
    } catch {
      // Ignore if blocked
    }
  }, []);

  const pushAlert = useCallback((key, alertObj) => {
    const id = `${key}-${Date.now()}`;
    const entry = {
      id,
      key,
      ...alertObj,
      status: 'ACTIVE',
      timestamp: new Date().toLocaleString(),
    };
    setPopupQueue((q) => [...q, entry]);
    setAlertHistory((h) => [entry, ...h].slice(0, 50));
  }, []);

  const resolveAlertsByKey = useCallback((key) => {
    setAlertHistory((h) =>
      h.map((item) =>
        item.key === key && item.status !== 'RESOLVED'
          ? { ...item, status: 'RESOLVED' }
          : item
      )
    );
  }, []);

  const handleAcknowledge = useCallback((alertId) => {
    setPopupQueue((q) => q.filter((item) => item.id !== alertId));
    setAlertHistory((h) =>
      h.map((item) =>
        item.id === alertId && item.status === 'ACTIVE'
          ? { ...item, status: 'ACKNOWLEDGED' }
          : item
      )
    );
  }, []);

  const refreshTelemetry = useCallback(async () => {
    try {
      const [latestRes, historyRes] = await Promise.all([
        fetch('/api/telemetry/latest', { cache: 'no-store' }),
        fetch('/api/telemetry/history', { cache: 'no-store' }),
      ]);
      if (!latestRes.ok || !historyRes.ok) throw new Error('Backend server unreachable');

      const latest = await latestRes.json();
      const hist = await historyRes.json();

      setData(latest);
      setHistory(hist.items || []);
      setFetchError('');
      if (latest.settings?.battery_capacity_ah) {
        setCapacityInput((prev) =>
          document.activeElement?.id === 'capacity-input'
            ? prev
            : String(latest.settings.battery_capacity_ah)
        );
      }

      // Evaluate emergency transitions from actual ESP32 telemetry
      const isOnline = Boolean(latest.online);
      const fire = isOnline && Boolean(latest.fire_detected);
      const highTemp = isOnline && Boolean(latest.high_temp_alert);
      const lowBattery = isOnline && Boolean(latest.low_battery);
      const poorAir = isOnline && latest.air_quality_status === 'poor';
      const disconnected = Boolean(latest.has_data) && !isOnline;

      const prev = prevConditionsRef.current;

      if (fire && !prev.fire) {
        pushAlert('fire', {
          type: 'Fire Detection',
          severity: 'CRITICAL',
          heading: '🔥 FIRE DETECTED!',
          message: 'Emergency! Fire detected by the drone heat sensor.',
          sensorValue:
            latest.temperature_c !== null
              ? `${latest.temperature_c} °C`
              : 'Heat Sensor Triggered',
          details: [
            `Detected Temperature: ${
              latest.temperature_c !== null ? `${latest.temperature_c} °C` : 'Digital Flame/Heat Triggered'
            }`,
            `Detection Time: ${new Date().toLocaleTimeString()}`,
            `ESP32 Buzzer: ${latest.buzzer_on ? 'ACTIVE' : 'STANDBY'}`,
          ],
        });
      } else if (!fire && prev.fire) {
        resolveAlertsByKey('fire');
      }

      if (highTemp && !prev.highTemp) {
        pushAlert('highTemp', {
          type: 'High Temperature',
          severity: 'CRITICAL',
          heading: '⚠️ HIGH TEMPERATURE ALERT!',
          message: 'Drone thermal sensor exceeded configured threshold.',
          sensorValue: `${latest.temperature_c} °C`,
          details: [
            `Actual Temperature: ${latest.temperature_c} °C`,
            `Configured Threshold: ${latest.temp_threshold_c} °C`,
          ],
        });
      } else if (!highTemp && prev.highTemp) {
        resolveAlertsByKey('highTemp');
      }

      if (lowBattery && !prev.lowBattery) {
        pushAlert('lowBattery', {
          type: 'Low Battery',
          severity: latest.critical_battery ? 'CRITICAL' : 'WARNING',
          heading: '🔋 LOW BATTERY WARNING!',
          message: latest.critical_battery
            ? 'Critical battery level! Land drone immediately.'
            : 'Battery voltage dropped below 11.60 V warning threshold.',
          sensorValue: `${latest.battery_v?.toFixed(2)} V (${latest.battery_pct}%)`,
          details: [
            `Battery Voltage: ${latest.battery_v?.toFixed(2)} V`,
            `Remaining Battery: ${latest.battery_pct}%`,
            `Estimated Flight Time: ${
              latest.est_flight_min !== null
                ? `${latest.est_flight_min} min`
                : 'Awaiting Current Data'
            }`,
          ],
        });
      } else if (!lowBattery && prev.lowBattery) {
        resolveAlertsByKey('lowBattery');
      }

      if (poorAir && !prev.poorAir) {
        pushAlert('poorAir', {
          type: 'Poor Air Quality',
          severity: 'WARNING',
          heading: '☣️ AIR QUALITY WARNING!',
          message: 'MQ sensor detected smoke or poor air quality.',
          sensorValue: `ADC ${latest.mq_raw} (POOR)`,
          details: [
            `MQ Sensor Reading: ${latest.mq_raw} ADC`,
            `Air Quality Status: ${latest.air_quality_status.toUpperCase()}`,
          ],
        });
      } else if (!poorAir && prev.poorAir) {
        resolveAlertsByKey('poorAir');
      }

      if (disconnected && !prev.disconnected) {
        pushAlert('disconnected', {
          type: 'ESP32 Disconnection',
          severity: 'CRITICAL',
          heading: '⚠️ DRONE CONNECTION LOST!',
          message: 'Telemetry link to ESP32 timed out.',
          sensorValue: 'DISCONNECTED',
          details: [
            `Last Successful Telemetry: ${
              latest.received_at ? new Date(latest.received_at).toLocaleString() : 'Never'
            }`,
            'Automatic reconnection active...',
          ],
        });
      } else if (!disconnected && prev.disconnected) {
        resolveAlertsByKey('disconnected');
      }

      prevConditionsRef.current = { fire, highTemp, lowBattery, poorAir, disconnected };
    } catch (err) {
      setFetchError(err.message || 'Connection error');
    }
  }, [pushAlert, resolveAlertsByKey]);

  useEffect(() => {
    refreshTelemetry();
    const timer = setInterval(refreshTelemetry, 500);
    return () => clearInterval(timer);
  }, [refreshTelemetry]);

  // Automatic Browser Emergency Buzzer for Critical Alerts
  const criticalAlarmActive =
    data.online && (data.fire_detected || data.high_temp_alert || data.critical_battery);

  useEffect(() => {
    if (!criticalAlarmActive || muted) return;

    const playAlarmTone = () => {
      try {
        const AudioCtx = window.AudioContext || window.webkitAudioContext;
        if (!AudioCtx) return;
        if (!audioCtxRef.current) audioCtxRef.current = new AudioCtx();
        const ctx = audioCtxRef.current;
        if (ctx.state === 'suspended') return;

        setAudioEnabled(true);
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.type = 'sawtooth';
        osc.frequency.setValueAtTime(1750, ctx.currentTime);
        osc.frequency.setValueAtTime(1250, ctx.currentTime + 0.14);
        gain.gain.value = 0.09;
        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start();
        osc.stop(ctx.currentTime + 0.28);
      } catch {
        // Autoplay blocked until user clicks Enable Audio
      }
    };

    playAlarmTone();
    const interval = setInterval(playAlarmTone, 650);
    return () => clearInterval(interval);
  }, [criticalAlarmActive, muted]);

  async function sendControl(patch) {
    await fetch('/api/control', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(patch),
    });
    refreshTelemetry();
  }

  function handleCapacitySave() {
    const val = parseFloat(capacityInput);
    if (!Number.isNaN(val) && val >= 0.2 && val <= 50) {
      sendControl({ battery_capacity_ah: val });
    }
  }

  const isLive = data.online && !fetchError;
  const batteryHealth = isLive ? data.battery_health : 'unknown';

  return (
    <div className="dashboard">
      <EmergencyPopup
        alert={popupQueue[0] || null}
        onAcknowledge={handleAcknowledge}
        muted={muted}
        onToggleMute={() => setMuted((m) => !m)}
      />

      {/* 1. Header */}
      <header className="glass-card header">
        <div>
          <h1 className="brand-title">DRON — Fire-Response Drone Mission Control</h1>
          <p className="brand-sub">
            Telemetry Link • Last Update:{' '}
            <strong>
              {data.received_at ? new Date(data.received_at).toLocaleTimeString() : 'Awaiting ESP32'}
            </strong>
          </p>
        </div>

        <div className="header-right">
          <span className="chip">
            IP: <strong>{isLive && data.ip_address ? data.ip_address : '--'}</strong>
          </span>
          <span className="chip">
            RSSI: <strong>{isLive && data.rssi !== null ? `${data.rssi} dBm` : '--'}</strong>
          </span>
          {!audioEnabled && (
            <button className="btn warn" onClick={unlockAudio}>
              Enable Audio
            </button>
          )}
          <button className="btn" onClick={() => setMuted((m) => !m)}>
            {muted ? 'Unmute Sound' : 'Mute Sound'}
          </button>
          <span className={`status-pill ${isLive ? 'connected' : 'disconnected'}`}>
            <span className="dot" />
            {isLive ? 'ESP32 Connected' : 'Disconnected'}
          </span>
        </div>
      </header>

      {!isLive && (
        <div className="disconnect-banner" role="alert">
          <span>
            ⚠️ ESP32 DISCONNECTED — Live telemetry paused.{' '}
            {fetchError ? `(${fetchError})` : 'Automatically reconnecting...'}
          </span>
          <span>
            Last Successful Update:{' '}
            {data.received_at ? new Date(data.received_at).toLocaleString() : 'None yet'}
          </span>
        </div>
      )}

      {/* 2. Large Battery Voltage Display & Battery Percentage */}
      <section className={`glass-card hero-battery ${batteryHealth}`}>
        <div className="section-label">Primary Power • 3S LiPo Battery Telemetry</div>
        <div className="battery-main">
          <div>
            <div className={`battery-voltage-giant ${batteryHealth}`}>
              {isLive && data.battery_v !== null ? `${data.battery_v.toFixed(2)} V` : '--.-- V'}
            </div>
            <div className="battery-meta-row">
              <span>
                State of Charge:{' '}
                <strong>{isLive && data.battery_pct !== null ? `${data.battery_pct}%` : '--%'}</strong>
              </span>
              <span>
                Health:{' '}
                <strong style={{ textTransform: 'uppercase' }}>
                  {isLive ? data.battery_health : 'Awaiting Data'}
                </strong>
              </span>
              {isLive && data.critical_battery && (
                <strong style={{ color: '#ef4444' }}>CRITICAL BATTERY (≤ 11.10 V)</strong>
              )}
              {isLive && !data.critical_battery && data.low_battery && (
                <strong style={{ color: '#f59e0b' }}>LOW BATTERY WARNING (≤ 11.60 V)</strong>
              )}
            </div>
            <div className="progress-track">
              <div
                className={`progress-fill ${batteryHealth}`}
                style={{ width: `${isLive && data.battery_pct !== null ? data.battery_pct : 0}%` }}
              />
            </div>
          </div>

          <TelemetryChart
            title="Battery Voltage Trend"
            unit="V"
            history={history}
            field="battery_v"
            color="#22c55e"
            stale={!isLive}
          />
        </div>
      </section>

      {/* 3. Large Estimated Remaining Flight Time Display */}
      <section className="glass-card">
        <div className="section-label">Dynamic Endurance • Flight Time Estimator</div>
        <div className="flight-hero">
          <div>
            {isLive && data.est_flight_min !== null ? (
              <div className="flight-time-big">{data.est_flight_min.toFixed(1)} min</div>
            ) : (
              <div className="flight-time-awaiting">Flight Time: Awaiting Current Data</div>
            )}

            <div className="stats-strip">
              <span>
                Remaining Capacity:{' '}
                <strong>
                  {isLive && data.remaining_capacity_ah !== null
                    ? `${data.remaining_capacity_ah.toFixed(3)} Ah`
                    : '--'}
                </strong>
              </span>
              <span>
                Instant Current:{' '}
                <strong>
                  {isLive && data.current_valid ? `${data.current_a.toFixed(2)} A` : 'Unavailable'}
                </strong>
              </span>
              <span>
                Avg Consumption:{' '}
                <strong>
                  {isLive && data.avg_current_a !== null ? `${data.avg_current_a.toFixed(2)} A` : '--'}
                </strong>
              </span>
              {isLive && data.low_flight_time && (
                <strong style={{ color: '#ef4444' }}>LOW FLIGHT TIME WARNING</strong>
              )}
            </div>
          </div>

          <div className="capacity-box">
            <label htmlFor="capacity-input" style={{ fontSize: '0.82rem', color: '#94a3b8' }}>
              Battery Capacity (Ah):
            </label>
            <input
              id="capacity-input"
              className="capacity-input"
              type="number"
              step="0.1"
              min="0.2"
              max="50"
              value={capacityInput}
              onChange={(e) => setCapacityInput(e.target.value)}
            />
            <button className="btn" onClick={handleCapacitySave}>
              Save
            </button>
          </div>
        </div>
      </section>

      {/* 4 & 5. Fire/Heat Monitoring (1 Switch) & LDR Monitoring (1 Switch) */}
      <section className="grid-2">
        <div className="glass-card">
          <div className="switch-row">
            <div>
              <div className="section-label" style={{ marginBottom: 4 }}>
                Fire / Heat Monitoring
              </div>
              <div style={{ fontSize: '0.84rem', color: '#94a3b8' }}>
                Threshold: <strong>{data.temp_threshold_c} °C</strong>
              </div>
            </div>
            <button
              className={`toggle-btn ${data.heat_sensor_enabled ? 'on' : 'off'}`}
              onClick={() => sendControl({ heat_sensor_enabled: !data.heat_sensor_enabled })}
            >
              HEAT SENSOR: {data.heat_sensor_enabled ? 'ON' : 'OFF'}
            </button>
          </div>

          {!data.heat_sensor_enabled ? (
            <div className="disabled-banner">HEAT SENSOR DISABLED</div>
          ) : (
            <div className="stats-strip" style={{ marginTop: 14 }}>
              <span>
                Temperature:{' '}
                <strong>
                  {isLive && data.temperature_c !== null ? `${data.temperature_c} °C` : 'Digital Sensor'}
                </strong>
              </span>
              <span>
                Status:{' '}
                <strong style={{ color: isLive && data.fire_detected ? '#ef4444' : '#22c55e' }}>
                  {isLive ? (data.fire_detected ? 'FIRE / HEAT DETECTED' : 'Normal') : 'Awaiting Data'}
                </strong>
              </span>
            </div>
          )}
        </div>

        <div className="glass-card">
          <div className="switch-row">
            <div>
              <div className="section-label" style={{ marginBottom: 4 }}>
                LDR Ambient Light Monitoring
              </div>
              <div style={{ fontSize: '0.84rem', color: '#94a3b8' }}>
                Auto-detects Bright / Dark conditions
              </div>
            </div>
            <button
              className={`toggle-btn ${data.ldr_sensor_enabled ? 'on' : 'off'}`}
              onClick={() => sendControl({ ldr_sensor_enabled: !data.ldr_sensor_enabled })}
            >
              LDR SENSOR: {data.ldr_sensor_enabled ? 'ON' : 'OFF'}
            </button>
          </div>

          {!data.ldr_sensor_enabled ? (
            <div className="disabled-banner">LDR SENSOR DISABLED</div>
          ) : (
            <div className="stats-strip" style={{ marginTop: 14 }}>
              <span>
                LDR Reading:{' '}
                <strong>{isLive && data.ldr_raw !== null ? `${data.ldr_raw} ADC` : '--'}</strong>
              </span>
              <span>
                Condition:{' '}
                <strong>{isLive ? (data.ldr_dark ? 'DARK (No Light)' : 'BRIGHT') : 'Awaiting Data'}</strong>
              </span>
            </div>
          )}
        </div>
      </section>

      {/* 6. Automatic Emergency Alert & Browser Buzzer */}
      <section className={`glass-card emergency-panel ${isLive && data.fire_detected ? 'fire' : 'safe'}`}>
        <div className="switch-row">
          <div>
            <div className="section-label" style={{ marginBottom: 4 }}>
              Emergency Alert &amp; Browser Buzzer
            </div>
            <h2 style={{ fontSize: '1.35rem', fontWeight: 800 }}>
              {isLive && data.fire_detected
                ? '🔥 FIRE DETECTED — EMERGENCY ALARM ACTIVE'
                : '✅ SAFE — NO FIRE EMERGENCY DETECTED'}
            </h2>
            {isLive && data.fire_detected && (
              <p style={{ fontSize: '0.88rem', color: '#fecaca', marginTop: 4 }}>
                Detected Temperature:{' '}
                {data.temperature_c !== null ? `${data.temperature_c} °C` : 'Heat Sensor Active'} •
                Timestamp: {data.received_at ? new Date(data.received_at).toLocaleTimeString() : '--'}
              </p>
            )}
          </div>

          <div style={{ display: 'flex', gap: 8, flexWrap: 'wrap' }}>
            {!audioEnabled && (
              <button className="btn warn" onClick={unlockAudio}>
                Enable Audio
              </button>
            )}
            <button className="btn" onClick={() => setMuted((m) => !m)}>
              {muted ? 'Unmute Buzzer' : 'Mute Buzzer'}
            </button>
          </div>
        </div>

        <div className="led-strip">
          <div className="led-badge">
            <span className={`led-orb red ${isLive && data.red_led ? 'on' : ''}`} />
            <span>Red Alert LED</span>
          </div>
          <div className="led-badge">
            <span className={`led-orb green ${isLive && data.green_led ? 'on' : ''}`} />
            <span>Green Safe LED</span>
          </div>
          <div className="led-badge">
            <span>
              Browser Buzzer:{' '}
              <strong>{criticalAlarmActive && !muted ? 'SOUNDING' : muted ? 'MUTED' : 'STANDBY'}</strong>
            </span>
          </div>
        </div>
      </section>

      {/* 7. Relay 1 and Relay 2 Status with Bulb Control */}
      <section className="grid-2">
        <div className="glass-card switch-row">
          <div>
            <div className="section-label" style={{ marginBottom: 4 }}>
              Relay Channel 1 (GPIO 25 • LEDs)
            </div>
            <div style={{ fontSize: '0.85rem', color: '#475569' }}>
              Mode: <strong>{data.ldr_sensor_enabled ? 'Automatic (LDR ON)' : 'Manual (LDR OFF)'}</strong>
            </div>
          </div>
          <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}>
            <div className="led-badge">
              <span className={`led-orb ${data.relay_1 ? 'green on' : 'grey'}`} />
              <strong>{data.relay_1 ? 'ON' : 'OFF'}</strong>
            </div>
            <button
              className={`bulb-btn ${data.relay_1 ? 'on' : 'off'}`}
              disabled={data.ldr_sensor_enabled}
              title={data.ldr_sensor_enabled ? 'Turn LDR SENSOR OFF for manual bulb control' : 'Toggle Relay 1'}
              onClick={() => sendControl({ relay_1_manual: !data.relay_1_manual })}
            >
              <span>💡</span>
              <span>{data.ldr_sensor_enabled ? 'Auto' : data.relay_1_manual ? 'Turn OFF' : 'Turn ON'}</span>
            </button>
          </div>
        </div>

        <div className="glass-card switch-row">
          <div>
            <div className="section-label" style={{ marginBottom: 4 }}>
              Relay Channel 2 (GPIO 13 • Auxiliary)
            </div>
            <div style={{ fontSize: '0.85rem', color: '#475569' }}>Live ESP32 Hardware Status</div>
          </div>
          <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}>
            <div className="led-badge">
              <span className={`led-orb ${data.relay_2 ? 'green on' : 'grey'}`} />
              <strong>{data.relay_2 ? 'ON' : 'OFF'}</strong>
            </div>
            <button
              className={`bulb-btn ${data.relay_2 ? 'on' : 'off'}`}
              onClick={() => sendControl({ relay_2_manual: !data.relay_2_manual })}
            >
              <span>💡</span>
              <span>{data.relay_2_manual ? 'Turn OFF' : 'Turn ON'}</span>
            </button>
          </div>
        </div>
      </section>

      {/* 8 & 9. Drone Altitude Monitoring & MQ Air Quality Monitoring */}
      <section className="grid-2">
        <div className="glass-card">
          <div className="section-label">Drone Altitude Monitoring (Ultrasonic)</div>
          <div style={{ display: 'flex', gap: 22, alignItems: 'baseline', flexWrap: 'wrap' }}>
            <div style={{ fontSize: '2.2rem', fontWeight: 800, color: '#38bdf8' }}>
              {isLive && data.valid && data.altitude_cm !== null
                ? `${data.altitude_cm.toFixed(1)} cm`
                : '-- cm'}
            </div>
            <div style={{ fontSize: '1.2rem', fontWeight: 700, color: '#cbd5e1' }}>
              {isLive && data.valid && data.altitude_ft !== null
                ? `${data.altitude_ft.toFixed(2)} ft`
                : '-- ft'}
            </div>
          </div>
          <div className="stats-strip" style={{ marginBottom: 12 }}>
            <span>
              Min: <strong>{data.min_altitude_cm !== null ? `${data.min_altitude_cm} cm` : '--'}</strong>
            </span>
            <span>
              Max: <strong>{data.max_altitude_cm !== null ? `${data.max_altitude_cm} cm` : '--'}</strong>
            </span>
          </div>
          <TelemetryChart
            title="Live Altitude"
            unit="cm"
            history={history}
            field="altitude_cm"
            color="#38bdf8"
            stale={!isLive}
          />
        </div>

        <div className="glass-card">
          <div className="section-label">MQ Air Quality Monitoring</div>
          <div style={{ display: 'flex', gap: 18, alignItems: 'baseline', flexWrap: 'wrap' }}>
            <div style={{ fontSize: '2.2rem', fontWeight: 800, color: '#38bdf8' }}>
              {isLive && data.mq_raw !== null ? `${data.mq_raw} ADC` : '-- ADC'}
            </div>
            <span
              className={`sev-pill ${
                data.air_quality_status === 'poor'
                  ? 'CRITICAL'
                  : data.air_quality_status === 'moderate'
                  ? 'WARNING'
                  : 'INFO'
              }`}
            >
              {isLive ? data.air_quality_status.toUpperCase() : 'AWAITING DATA'}
            </span>
          </div>
          <div className="stats-strip" style={{ marginBottom: 12 }}>
            <span>Safe &lt; 600</span>
            <span>Moderate 600–1399</span>
            <span>Poor ≥ 1400</span>
          </div>
          <TelemetryChart
            title="MQ Air Quality History"
            unit="ADC"
            history={history}
            field="mq_raw"
            color="#f59e0b"
            stale={!isLive}
          />
        </div>
      </section>

      {/* 10. Real-Time Telemetry Graphs & Emergency Notification History */}
      <section className="glass-card">
        <div className="section-label">Real-Time Telemetry Graphs</div>
        <div className="graphs-grid">
          <TelemetryChart title="Battery Voltage" unit="V" history={history} field="battery_v" color="#16a34a" stale={!isLive} />
          <TelemetryChart title="Battery Current" unit="A" history={history} field="current_a" color="#0284c7" stale={!isLive} />
          <TelemetryChart title="Estimated Flight Time" unit="min" history={history} field="est_flight_min" color="#7c3aed" stale={!isLive} />
          <TelemetryChart title="Drone Altitude" unit="cm" history={history} field="altitude_cm" color="#0284c7" stale={!isLive} />
          <TelemetryChart title="Temperature" unit="°C" history={history} field="temperature_c" color="#dc2626" stale={!isLive} />
          <TelemetryChart title="MQ Air Quality" unit="ADC" history={history} field="mq_raw" color="#d97706" stale={!isLive} />
          <TelemetryChart title="LDR Light Sensor" unit="ADC" history={history} field="ldr_raw" color="#ca8a04" stale={!isLive} />
        </div>
      </section>

      <section className="glass-card">
        <div className="section-label">Emergency Notification History</div>
        {alertHistory.length === 0 ? (
          <p style={{ color: '#94a3b8', fontSize: '0.88rem' }}>
            No emergency alerts recorded in this session.
          </p>
        ) : (
          <div style={{ overflowX: 'auto' }}>
            <table className="history-table">
              <thead>
                <tr>
                  <th>Alert Type</th>
                  <th>Date &amp; Time</th>
                  <th>Sensor Value</th>
                  <th>Severity</th>
                  <th>Status</th>
                </tr>
              </thead>
              <tbody>
                {alertHistory.map((item) => (
                  <tr key={item.id}>
                    <td>{item.type}</td>
                    <td>{item.timestamp}</td>
                    <td>{item.sensorValue}</td>
                    <td>
                      <span className={`sev-pill ${item.severity}`}>{item.severity}</span>
                    </td>
                    <td>
                      <strong>{item.status}</strong>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </section>
    </div>
  );
}
