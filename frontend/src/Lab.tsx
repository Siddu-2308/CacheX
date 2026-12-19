import React from 'react';
import { useState } from 'react';
import { Store } from './store';
import { command, demo } from './client';
import { fmt, latency } from './format';
import Panel from './Panel';
export default function Lab() {
  const [count, setCount] = useState(500),
    [clients, setClients] = useState(4),
    [ratio, setRatio] = useState(80),
    [policy, setPolicy] = useState('lru'),
    [runs, setRuns] = useState<any[]>([]),
    [busy, setBusy] = useState(false),
    [err, setErr] = useState('');
  async function run() {
    setBusy(true);
    try {
      const lab = new Store();
      lab.limit = 2600;
      lab.policy = policy;
      const samples: number[] = [];
      let index = 0,
        hits = 0,
        miss = 0;
      const start = performance.now();
      // Claim a unique operation before awaiting I/O. Clients share one JS event loop.
      async function runClient() {
        while (index < count) {
          const operation = index++,
            key = 'bench:' + ((operation * 37) % 61),
            read = (operation * 13) % 100 < ratio,
            startedAt = performance.now(),
            args = read ? ['GET', key] : ['SET', key, String(operation)];
          const out = demo
            ? await Promise.resolve(lab.execute(args))
            : await command(args);
          samples.push(performance.now() - startedAt);
          if (read) out === null ? miss++ : hits++;
        }
      }
      await Promise.all(Array.from({ length: clients }, runClient));
      const rate = (count * 1000) / (performance.now() - start);
      samples.sort((a, b) => a - b);
      setRuns((old) => [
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
      setErr(String(e));
    } finally {
      setBusy(false);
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
          ['Operations', count, setCount, 10000],
          ['Clients', clients, setClients, 16],
          ['Read %', ratio, setRatio, 100],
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
            <select value={policy} onChange={(e) => setPolicy(e.target.value)}>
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
