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
function App() {
  const current = () =>
    Math.max(
      0,
      pages.findIndex((p) => '#' + slug(p) === location.hash),
    );
  const [page, P] = useState(current),
    [info, S] = useState<any[]>([0, 0, 0, '—', 0, 0, 0, 0]),
    [samples, A] = useState<number[]>([]),
    [rate, T] = useState(0),
    [err, E] = useState('');
  useEffect(() => {
    let handler = () => P(current());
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
          i = await status();
        if (!alive) return;
        S(i);
        A((old) => [...old.slice(-39), performance.now() - start]);
        T(last ? Math.max(0, ((i[6] - last) * 1000) / (start - stamp)) : 0);
        last = i[6];
        stamp = start;
        E('');
      } catch (e) {
        if (alive) E(String(e));
      }
    }
    poll();
    let id = setInterval(poll, 1500);
    return () => {
      alive = false;
      clearInterval(id);
    };
  }, []);
  const cards = [
    ['Stored keys', fmt(info[0]), 'Across all data types'],
    [
      'Memory usage',
      fmt(info[1] / 1024) + ' KiB',
      'of ' + fmt(info[2] / 1024) + ' KiB allocated',
    ],
    [
      'Cache hit ratio',
      info[4] + info[5]
        ? fmt((100 * info[4]) / (info[4] + info[5])) + '%'
        : '—',
      info[4] + ' hits / ' + info[5] + ' misses',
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
                    ['Policy', String(info[3]).toUpperCase()],
                    ['Clients', clientCount],
                    ['Uptime', info[7] + ' s'],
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
