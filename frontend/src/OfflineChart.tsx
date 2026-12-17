import React from 'react';
export default function LineChart({ samples }: { samples: number[] }) {
  let max = Math.max(0.1, ...samples) * 1.1;
  let points = samples.map((v, i) => [
    (i * 600) / Math.max(1, samples.length - 1),
    112 - (v / max) * 96,
  ]);
  let path = points.map(([x, y], i) => (i ? 'L' : 'M') + x + ' ' + y).join(' ');
  return (
    <div className="plot">
      <div className="ticks">
        <span>{max.toFixed(2)}</span>
        <span>{(max / 2).toFixed(2)}</span>
        <span>0 ms</span>
      </div>
      <svg
        role="img"
        aria-label="Recorded latency samples"
        viewBox="0 0 600 120"
        preserveAspectRatio="none"
      >
        <defs>
          <linearGradient id="fill" x2="0" y2="1">
            <stop stopColor="#35d7bd" stopOpacity=".23" />
            <stop offset="1" stopColor="#35d7bd" stopOpacity="0" />
          </linearGradient>
        </defs>
        {[16, 64, 112].map((y) => (
          <path
            key={y}
            d={'M0 ' + y + ' H600'}
            stroke="#29333e"
            strokeDasharray="4 5"
          />
        ))}
        {path && (
          <>
            <path d={path + ' L600 115 H0 Z'} fill="url(#fill)" />
            <path
              d={path}
              fill="none"
              stroke="#49dec5"
              strokeWidth="2"
              vectorEffect="non-scaling-stroke"
            />
          </>
        )}
      </svg>
    </div>
  );
}
