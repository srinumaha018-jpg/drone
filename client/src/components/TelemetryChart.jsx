export default function TelemetryChart({
  title,
  unit,
  history,
  field,
  color = '#38bdf8',
  stale = false,
}) {
  const points = history
    .map((item, idx) => ({
      idx,
      value: item[field],
      time: item.received_at,
    }))
    .filter((p) => typeof p.value === 'number' && !Number.isNaN(p.value));

  const latestVal = points.length > 0 ? points[points.length - 1].value : null;

  const width = 320;
  const height = 88;
  const pad = 8;

  let pathD = '';
  if (points.length >= 2) {
    const vals = points.map((p) => p.value);
    const min = Math.min(...vals);
    const max = Math.max(...vals);
    const span = max - min || 1;

    pathD = points
      .map((p, i) => {
        const x = pad + (i / (points.length - 1)) * (width - pad * 2);
        const y = height - pad - ((p.value - min) / span) * (height - pad * 2);
        return `${i === 0 ? 'M' : 'L'} ${x.toFixed(1)} ${y.toFixed(1)}`;
      })
      .join(' ');
  }

  return (
    <div className="chart-card" style={{ opacity: stale ? 0.6 : 1 }}>
      <div className="chart-header">
        <span className="chart-title">{title}</span>
        <span className="chart-current">
          {latestVal !== null ? `${latestVal} ${unit}` : `Awaiting data`}
        </span>
      </div>

      <svg
        viewBox={`0 0 ${width} ${height}`}
        width="100%"
        height={height}
        role="img"
        aria-label={`${title} real-time graph`}
      >
        <line x1={pad} y1={height - pad} x2={width - pad} y2={height - pad} stroke="rgba(148,163,184,0.18)" />
        {points.length >= 2 ? (
          <path d={pathD} fill="none" stroke={color} strokeWidth="2.4" strokeLinecap="round" strokeLinejoin="round" />
        ) : (
          <text x={width / 2} y={height / 2 + 4} textAnchor="middle" fill="#64748b" fontSize="11">
            {points.length === 1 ? 'Collecting next sample...' : 'No samples yet'}
          </text>
        )}
      </svg>
    </div>
  );
}
