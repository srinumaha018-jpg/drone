import { useEffect } from 'react';

export default function EmergencyPopup({ alert, onAcknowledge, muted, onToggleMute }) {
  useEffect(() => {
    if (!alert) return;
    const onKeyDown = (e) => {
      if (e.key === 'Escape') onAcknowledge(alert.id);
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [alert, onAcknowledge]);

  if (!alert) return null;

  return (
    <div className="modal-backdrop" role="dialog" aria-modal="true" aria-labelledby="emergency-modal-title">
      <div className={`modal-card ${alert.severity}`}>
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: 10 }}>
          <span className={`sev-pill ${alert.severity}`}>{alert.severity}</span>
          <span style={{ fontSize: '0.8rem', color: '#cbd5e1' }}>{alert.timestamp}</span>
        </div>

        <h2 id="emergency-modal-title" className="modal-heading">
          {alert.heading}
        </h2>
        <p className="modal-msg">{alert.message}</p>

        <div className="modal-details">
          {alert.details.map((line, i) => (
            <div key={i}>{line}</div>
          ))}
        </div>

        <div className="modal-actions">
          <button className="btn warn" onClick={onToggleMute}>
            {muted ? 'UNMUTE SOUND' : 'MUTE SOUND'}
          </button>
          <button className="btn danger" autoFocus onClick={() => onAcknowledge(alert.id)}>
            ACKNOWLEDGE
          </button>
        </div>
      </div>
    </div>
  );
}
