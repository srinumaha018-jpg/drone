export default function TelemetryChart({
  title,
  unit,
  history,
  field,
  color = '#0284c7',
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

  const width = 920;
  const height = 180;
  const pad = 14;
  const gradId = `grad-${field}`;

  let pathD = '';
  let areaD = '';
  if (points.length >= 2) {
    const vals = points.map((p) => p.value);
    const min = Math.min(...vals);
    const max = Math.max(...vals);
    const span = max - min || 1;

    const coords = points.map((p, i) => {
      const x = pad + (i / (points.length - 1)) * (width - pad * 2);
      const y = height - pad - ((p.value - min) / span) * (height - pad * 2);
      return { x, y };
    });

    pathD = coords
      .map((c, i) => `${i === 0 ? 'M' : 'L'} ${c.x.toFixed(1)} ${c.y.toFixed(1)}`)
      .join(' ');
    areaD = `${pathD} L ${coords[coords.length - 1].x.toFixed(1)} ${height - pad} L ${coords[0].x.toFixed(1)} ${height - pad} Z`;
  }

  return (
    <div className="chart-card" style={{ opacity: stale ? 0.68 : 1 }}>
      <div className="chart-header">
        <span className="chart-title">{title}</span>
        <span className="chart-current" style={{ color }}>
          {latestVal !== null ? `${latestVal} ${unit}` : 'Awaiting data'}
        </span>
      </div>

      <svg
        viewBox={`0 0 ${width} ${height}`}
        width="100%"
        height={height}
        role="img"
        aria-label={`${title} real-time graph`}
      >
        <defs>
          <linearGradient id={gradId} x1="0" y1="0" x2="0" y2="1">
            <stop offset="0%" stopColor={color} stopOpacity="0.26" />
            <stop offset="100%" stopColor={color} stopOpacity="0.02" />
          </linearGradient>
        </defs>
        <line x1={pad} y1={height - pad} x2={width - pad} y2={height - pad} stroke="#cbd5e1" />
        <line x1={pad} y1={height / 2} x2={width - pad} y2={height / 2} stroke="#e2e8f0" strokeDasharray="5 5" />
        {points.length >= 2 ? (
          <>
            <path d={areaD} fill={`url(#${gradId})`} />
            <path
              d={pathD}
              fill="none"
              stroke={color}
              strokeWidth="3.2"
              strokeLinecap="round"
              strokeLinejoin="round"
            />
          </>
        ) : (
          <text x={width / 2} y={height / 2 + 5} textAnchor="middle" fill="#64748b" fontSize="14">
            {points.length === 1 ? 'Collecting next sample...' : 'No samples yet'}
          </text>
        )}
      </svg>
    </div>
  );
}
