import Management from './Management';
import Lab from './Lab';
import Visualizer from './Visualizer';
import Terminal from './Terminal';
import Explorer from './Explorer';
import Panel from './Panel';
import React, { useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { clientCount, demo, status } from './client';
import LineChart from '@latency-chart';
import './style.css';
const pages = [
  'Overview',
  'Key explorer',
  'Command terminal',
  'Algorithm visualizer',
  'Performance lab',
  'Server management',
];
const icons = ['▦', '▤', '›_', '◇', '⌁', '⚙'];
import { fmt, latency } from './format';
const descriptions = [
  'Live telemetry and keyspace activity.',
  'Inspect values, types, and expiration deadlines.',
  'Run commands against the current connection.',
  'Trace how a bounded cache chooses its next victim.',
  'Measure a workload on your current connection.',
  'Inspect the running instance and its persistence settings.',
];
const slug = (p: string) => p.toLowerCase().replaceAll(' ', '-');
const current = () =>
  Math.max(
    0,
    pages.findIndex((p) => '#' + slug(p) === location.hash),
  );
function App() {
  const [page, setPage] = useState(current),
    [info, setInfo] = useState<any[]>([0, 0, 0, '—', 0, 0, 0, 0]),
    [samples, setSamples] = useState<number[]>([]),
    [rate, setRate] = useState(0),
    [err, setErr] = useState('');
  useEffect(() => {
    let handler = () => setPage(current());
    addEventListener('hashchange', handler);
    return () => removeEventListener('hashchange', handler);
  }, []);
  useEffect(() => {
    let alive = true,
      last = 0,
      stamp = performance.now();
    async function poll() {
      try {
        const start = performance.now(),
          latest = await status();
        if (!alive) return;
        setInfo(latest);
        setSamples((old) => [...old.slice(-39), performance.now() - start]);
        setRate(
          last ? Math.max(0, ((latest[6] - last) * 1000) / (start - stamp)) : 0,
        );
        last = latest[6];
        stamp = start;
        setErr('');
      } catch (e) {
        if (alive) setErr(String(e));
      }
    }
    poll();
    let id = setInterval(poll, 1500);
    return () => {
      alive = false;
      clearInterval(id);
    };
  }, []);
  // INFO has the same field order in both engines.
  const [keyCount, usedBytes, limitBytes, policy, hits, misses, , uptime] =
    info;
  const cards = [
    ['Stored keys', fmt(keyCount), 'Across all data types'],
    [
      'Memory usage',
      fmt(usedBytes / 1024) + ' KiB',
      'of ' + fmt(limitBytes / 1024) + ' KiB allocated',
    ],
    [
      'Cache hit ratio',
      hits + misses ? fmt((100 * hits) / (hits + misses)) + '%' : '—',
      hits + ' hits / ' + misses + ' misses',
    ],
    ['Throughput', fmt(rate), 'operations / second'],
  ];
  return (
    <div className="layout">
      <aside>
        <div className="brand">
          <strong>≋</strong> CacheX
        </div>
        <div className="navgroup">WORKSPACE</div>
        <nav>
          {pages.map((p, i) => (
            <a
              className={page === i ? 'active' : ''}
              key={p}
              href={'#' + slug(p)}
            >
              <i>{icons[i]}</i>
              {p}
            </a>
          ))}
        </nav>
        <div className="instance">
          <em /> {demo ? 'Browser instance' : 'Local instance'}
          <small>{demo ? 'In-memory simulation' : 'Native database'}</small>
        </div>
      </aside>
      <main>
        <div className="top">
          <span>
            Workspace <i>/</i> <b>{pages[page]}</b>
          </span>
          <span className="mode">
            <em />
            {demo ? 'Browser demo' : 'Native server'}
          </span>
        </div>
        <section className="heading">
          <div className="eyebrow">DATABASE CONSOLE</div>
          <h1>{pages[page]}</h1>
          <p>{descriptions[page]}</p>
        </section>
        {err && <p role="alert">{err}</p>}
        {page === 0 ? (
          <>
            <div className="cards">
              {cards.map(([k, v, d], i) => (
                <article key={k}>
                  <div>
                    {k}
                    <i>{['▤', '▦', '◎', '⌁'][i]}</i>
                  </div>
                  <strong>{v}</strong>
                  <small>{d}</small>
                </article>
              ))}
            </div>
            <div className="split">
              <Panel
                title="Response latency"
                side={
                  <small>
                    <em /> {demo ? 'Browser samples' : 'HTTP samples'}
                  </small>
                }
              >
                <strong className="measure">
                  {latency(samples.at(-1) || 0)}
                </strong>
                <LineChart samples={samples} />
                <div className="axis">
                  <span>Oldest sample</span>
                  <span>Now</span>
                </div>
              </Panel>
              <Panel title="Instance details">
                <dl>
                  {[
                    ['Engine', demo ? 'Simulator' : 'Native C++'],
                    ['Policy', String(policy).toUpperCase()],
                    ['Clients', clientCount],
                    ['Uptime', uptime + ' s'],
                  ].map(([k, v]) => (
                    <React.Fragment key={k}>
                      <dt>{k}</dt>
                      <dd>{v}</dd>
                    </React.Fragment>
                  ))}
                </dl>
              </Panel>
            </div>
            <Explorer compact />
          </>
        ) : page === 1 ? (
          <Explorer />
        ) : page === 2 ? (
          <Terminal />
        ) : page === 3 ? (
          <Visualizer />
        ) : page === 4 ? (
          <Lab />
        ) : (
          <Management info={info} />
        )}
      </main>
    </div>
  );
}
createRoot(document.getElementById('root')!).render(<App />);
