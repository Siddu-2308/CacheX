import React from 'react';
import {
  ResponsiveContainer,
  AreaChart,
  Area,
  CartesianGrid,
  YAxis,
  Tooltip,
} from 'recharts';
export default function LatencyChart({ samples }: { samples: number[] }) {
  return (
    <div style={{ height: 110 }}>
      <ResponsiveContainer width="100%" height="100%">
        <AreaChart data={samples.map((ms, index) => ({ ms, index }))}>
          <CartesianGrid
            vertical={false}
            stroke="#293440"
            strokeDasharray="4 5"
          />
          <YAxis
            width={40}
            tick={{ fill: '#91a5b8', fontSize: 10 }}
            tickFormatter={(n) => n.toFixed(1)}
            axisLine={false}
            tickLine={false}
          />
          <Tooltip
            contentStyle={{ background: '#121a24', borderColor: '#293440' }}
            formatter={(value) => [Number(value).toFixed(3) + ' ms', 'Latency']}
          />
          <Area
            type="linear"
            dataKey="ms"
            stroke="#62dec4"
            fill="#246056"
            fillOpacity={0.45}
            isAnimationActive={false}
          />
        </AreaChart>
      </ResponsiveContainer>
    </div>
  );
}
