import React from 'react';
import { useState } from 'react';
import { Store } from './store';
import { command, demo } from './client';
import { fmt, latency } from './format';
import Panel from './Panel';
export default function Lab() {
  const [count, N] = useState(500),
    [clients, C] = useState(4),
    [ratio, R] = useState(80),
    [policy, P] = useState('lru'),
    [runs, S] = useState<any[]>([]),
    [busy, B] = useState(false),
    [err, E] = useState('');
  async function run() {
    B(true);
    try {
      const lab = new Store();
      lab.limit = 2600;
      lab.policy = policy;
      const samples: number[] = [];
      let index = 0,
        hits = 0,
        miss = 0;
      const start = performance.now();
      await Promise.all(
        Array.from({ length: clients }, async () => {
          while (index < count) {
            let i = index++,
              k = 'bench:' + ((i * 37) % 61),
              read = (i * 13) % 100 < ratio,
              t = performance.now(),
              a = read ? ['GET', k] : ['SET', k, String(i)];
            const out = demo
              ? await Promise.resolve(lab.execute(a))
              : await command(a);
            samples.push(performance.now() - t);
            if (read) out === null ? miss++ : hits++;
          }
        }),
      );
      const rate = (count * 1000) / (performance.now() - start);
      samples.sort((a, b) => a - b);
      S((old) => [
        [
          demo ? policy : 'native',
          Math.round(rate),
          ...[0.5, 0.95, 0.99].map((p) =>
            latency(samples[Math.ceil(count * p) - 1]),
          ),
          hits + '/' + miss,
        ],
        ...old,
      ]);
    } catch (e) {
      E(String(e));
    } finally {
      B(false);
    }
  }
  return (
    <Panel
      title="Workload runner"
      side={<small>{demo ? 'Browser event loop' : 'HTTP round trips'}</small>}
    >
      <p>
        {demo
          ? 'Each run starts with an empty 2.6 KB simulated cache. Clients share the browser event loop.'
          : 'Runs against live bench:* keys and may evict resident data.'}
      </p>
      <div className="toolbar">
        {[
          ['Operations', count, N, 10000],
          ['Clients', clients, C, 16],
          ['Read %', ratio, R, 100],
        ].map(([k, v, set, max]: any) => (
          <label key={k}>
            {k}
            <input
              type="number"
              min={k === 'Read %' ? 0 : 1}
              max={max}
              value={v}
              onChange={(e) =>
                set(
                  Math.max(
                    k === 'Read %' ? 0 : 1,
                    Math.min(max, Math.floor(+e.target.value)),
                  ),
                )
              }
            />
          </label>
        ))}
        {demo && (
          <label>
            Policy
            <select value={policy} onChange={(e) => P(e.target.value)}>
              {['lru', 'lfu', 'fifo'].map((x) => (
                <option key={x}>{x}</option>
              ))}
            </select>
          </label>
        )}
        <button
          disabled={busy}
          onClick={() => {
            if (demo || confirm('Run workload on live keys?')) run();
          }}
        >
          {busy ? 'Running…' : 'Run workload'}
        </button>
      </div>
      {runs.map(([p, rate, p50, p95, p99, hm], i) => (
        <article className="result" key={i}>
          <b>
            {p.toUpperCase()} · {fmt(rate)} ops/s
          </b>
          <meter value={rate} max={Math.max(...runs.map((x) => x[1]))} />
          <p>
            P50 {p50} · P95 {p95} · P99 {p99} · hits/misses {hm}
          </p>
        </article>
      ))}
      {err && <p>{err}</p>}
    </Panel>
  );
}
