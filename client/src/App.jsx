import { useEffect, useRef, useState } from 'react';

const MAX_RANGE_CM = 400;

function getAirQualityLabel(mqRaw) {
  if (mqRaw < 600) return { label: 'Good', cls: 'ok' };
  if (mqRaw < 1400) return { label: 'Moderate', cls: 'warn' };
  return { label: 'Poor / Smoke', cls: 'danger' };
}

export default function App() {
  const [data, setData] = useState({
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
    online: false,
    received_at: null,
  });
  const [history, setHistory] = useState([]);
  const [muted, setMuted] = useState(false);
  const [error, setError] = useState('');
  const audioCtxRef = useRef(null);

  async function refreshTelemetry() {
    try {
      const [latestRes, historyRes] = await Promise.all([
        fetch('/api/telemetry/latest', { cache: 'no-store' }),
        fetch('/api/telemetry/history', { cache: 'no-store' }),
      ]);
      if (!latestRes.ok || !historyRes.ok) throw new Error('Backend API unavailable');
      const latestData = await latestRes.json();
      const historyData = await historyRes.json();
      setData(latestData);
      setHistory(historyData.items || []);
      setError('');
    } catch (err) {
      setError(err.message || 'Failed to fetch telemetry');
    }
  }

  async function updateControl(patch) {
    await fetch('/api/control', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(patch),
    });
    refreshTelemetry();
  }

  async function simulateTelemetry(mode) {
    const isAlert = mode === 'alert';
    const payload = isAlert
      ? {
          altitude_cm: 85.4,
          valid: true,
          battery_v: 11.45,
          burn_rate_v_min: 0.14,
          ldr_raw: 650,
          fire_detected: true,
          mq_raw: 1850,
          rssi: -52,
          ip_address: '192.168.43.105',
          device_id: 'esp32-drone-1',
          uptime_ms: Math.floor(performance.now()),
        }
      : {
          altitude_cm: Number((40 + Math.random() * 180).toFixed(1)),
          valid: true,
          battery_v: 12.28,
          burn_rate_v_min: 0.07,
          ldr_raw: 2900,
          fire_detected: false,
          mq_raw: 340,
          rssi: -49,
          ip_address: '192.168.43.105',
          device_id: 'esp32-drone-1',
          uptime_ms: Math.floor(performance.now()),
        };

    await fetch('/api/telemetry', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    refreshTelemetry();
  }

  // Web Audio buzzer when fire/heat is detected
  useEffect(() => {
    if (!data.fire_detected || muted) return;

    const playBeep = () => {
      try {
        const AudioCtx = window.AudioContext || window.webkitAudioContext;
        if (!AudioCtx) return;
        if (!audioCtxRef.current) audioCtxRef.current = new AudioCtx();
        const ctx = audioCtxRef.current;
        if (ctx.state === 'suspended') ctx.resume();

        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.type = 'square';
        osc.frequency.value = 1800;
        gain.gain.value = 0.08;
        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start();
        osc.stop(ctx.currentTime + 0.18);
      } catch {
        // Ignore audio autoplay restrictions before user interaction
      }
    };

    playBeep();
    const beepTimer = setInterval(playBeep, 700);
    return () => clearInterval(beepTimer);
  }, [data.fire_detected, muted]);

  useEffect(() => {
    refreshTelemetry();
    const timer = setInterval(refreshTelemetry, 500);
    return () => clearInterval(timer);
  }, []);

  const gaugePct = data.valid
    ? Math.max(0, Math.min(100, (data.altitude_cm / MAX_RANGE_CM) * 100))
    : 0;
  const airQuality = getAirQualityLabel(data.mq_raw);

  return (
    <main className="page">
      <header className="topbar">
        <div>
          <h1 className="title">DRON — Fire-Response Drone Mission Control</h1>
          <p className="subtitle">
            Wi-Fi: <strong>Nothing Phone (3a)_2505</strong> | Device: <strong>{data.device_id}</strong>
          </p>
        </div>
        <div className="status-group">
          <span className="ip-chip">
            ESP32 IP: <strong>{data.ip_address || '--'}</strong> ({data.rssi} dBm)
          </span>
          <span className={`badge ${data.online ? 'online' : 'offline'}`}>
            {data.online ? 'ESP32 Connected' : 'ESP32 Disconnected'}
          </span>
        </div>
      </header>

      {error && (
        <div className="alert-banner">
          <span>Connection notice: {error}</span>
        </div>
      )}

      {data.low_battery && (
        <div className="alert-banner">
          <span>LOW BATTERY WARNING ({data.battery_v.toFixed(2)}V &le; 11.6V) — STOP FLIGHT NOW!</span>
        </div>
      )}

      {data.fire_detected && (
        <div className="alert-banner">
          <span>HEAT / FIRE DETECTED — BUZZER ACTIVE! READY TO DROP FIRE BALL</span>
          <button className="btn" onClick={() => setMuted((m) => !m)}>
            {muted ? 'Unmute Web Buzzer' : 'Mute Web Buzzer'}
          </button>
        </div>
      )}

      <section className="grid">
        <div className="card">
          <div className="card-label">Altitude (Ultrasonic)</div>
          <div>
            <span className="card-value">
              {data.valid ? data.altitude_cm.toFixed(1) : '--'}
            </span>
            <span className="card-unit">cm</span>
          </div>
          <div className="sub-metric">
            In Feet: <strong>{data.valid ? `${data.altitude_ft.toFixed(2)} ft` : '--'}</strong>
          </div>
          <div className="gauge-track">
            <div className="gauge-fill" style={{ width: `${gaugePct.toFixed(1)}%` }} />
          </div>
        </div>

        <div className="card">
          <div className="card-label">Battery &amp; Flight Time</div>
          <div>
            <span className={`card-value ${data.low_battery ? 'danger' : 'ok'}`}>
              {data.battery_v.toFixed(2)}
            </span>
            <span className="card-unit">V</span>
          </div>
          <div className="sub-metric">
            Est. Flight Time: <strong>{data.est_flight_min.toFixed(1)} min</strong>
          </div>
          <div className="sub-metric">
            Burn Rate: <strong>{data.burn_rate_v_min.toFixed(3)} V/min</strong> (Warn &le; 11.6V)
          </div>
        </div>

        <div className="card">
          <div className="card-label">Fire / Heat Sensor &amp; LEDs</div>
          <div>
            <span className={`card-value ${data.fire_detected ? 'danger' : 'ok'}`} style={{ fontSize: '1.45rem' }}>
              {data.fire_detected ? 'HEAT DETECTED' : 'NO FIRE / SAFE'}
            </span>
          </div>
          <div>
            <span className={`buzzer-pill ${data.buzzer_on ? 'active' : 'idle'}`}>
              Buzzer: {data.buzzer_on ? 'ON (ALARM)' : 'OFF'}
            </span>
          </div>
          <div className="led-row">
            <div className="led-item">
              <span className={`led-dot red ${data.red_led ? 'on' : ''}`} />
              <span>Red LED</span>
            </div>
            <div className="led-item">
              <span className={`led-dot green ${data.green_led ? 'on' : ''}`} />
              <span>Green LED</span>
            </div>
          </div>
        </div>

        <div className="card">
          <div className="card-label">MQ Air Quality Sensor</div>
          <div>
            <span className={`card-value ${airQuality.cls}`}>
              {data.mq_raw}
            </span>
            <span className="card-unit">ADC</span>
          </div>
          <div className="sub-metric">
            Air Quality: <strong>{airQuality.label}</strong>
          </div>
        </div>
      </section>

      <section className="card" style={{ marginBottom: 16 }}>
        <div className="row-between">
          <div>
            <div className="card-label" style={{ marginBottom: 4 }}>
              LDR Sensor &amp; LED Relay Controls
            </div>
            <div className="sub-metric" style={{ marginTop: 0 }}>
              Light: <strong>{data.ldr_dark ? 'Dark (No Light)' : 'Bright'}</strong> (LDR: {data.ldr_raw}) |{' '}
              Relay LEDs: <strong>{data.led_relay ? 'ON' : 'OFF'}</strong>
            </div>
          </div>
          <div className="controls-row" style={{ marginTop: 0 }}>
            <button
              className={`btn ${data.manual_led ? 'active' : ''}`}
              onClick={() => updateControl({ manual_led: !data.manual_led })}
            >
              LEDs: {data.manual_led ? 'ON' : 'OFF'}
            </button>
            <button
              className={`btn ${data.ldr_auto ? 'active' : ''}`}
              onClick={() => updateControl({ ldr_auto: !data.ldr_auto })}
            >
              LDR Auto Sensor: {data.ldr_auto ? 'ON' : 'OFF'}
            </button>
          </div>
        </div>
      </section>

      <section className="card">
        <div className="row-between">
          <span className="card-label" style={{ marginBottom: 0 }}>
            Recent Altitude History ({history.length} samples)
          </span>
          <div className="controls-row" style={{ marginTop: 0 }}>
            <button className="btn" onClick={() => simulateTelemetry('normal')}>
              Simulate Normal
            </button>
            <button className="btn danger" onClick={() => simulateTelemetry('alert')}>
              Simulate Fire + 11.45V
            </button>
          </div>
        </div>
        <div className="history-list" aria-label="Altitude history chart">
          {history.length === 0 ? (
            <span style={{ color: '#64748b', fontSize: '0.85rem' }}>
              No telemetry samples yet. Power on ESP32 or click a Simulate button.
            </span>
          ) : (
            history.map((item, idx) => {
              const hPct = item.valid
                ? Math.max(6, Math.min(100, (item.altitude_cm / MAX_RANGE_CM) * 100))
                : 4;
              return (
                <div
                  key={`${item.received_at}-${idx}`}
                  className="history-bar"
                  style={{ height: `${hPct}%` }}
                  title={`${item.altitude_cm} cm (${item.altitude_ft} ft) | ${item.battery_v}V`}
                />
              );
            })
          )}
        </div>
      </section>
    </main>
  );
}
