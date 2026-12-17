import React from 'react';
import { useState, useEffect } from 'react';
import { Store } from './store';
import Panel from './Panel';
export default function Visualizer() {
  const [s] = useState(() => {
      let s = new Store();
      s.limit = 310;
      ['A', 'B', 'C'].forEach((k) => s.execute(['SET', k, '1']));
      return s;
    }),
    [before, B] = useState(''),
    [, tick] = useState(0);
  useEffect(() => {
    let id = setInterval(() => {
      s.sweep();
      tick((i) => i + 1);
    }, 250);
    return () => clearInterval(id);
  }, []);
  function act(a: string[]) {
    B([...s.rows.keys()].join(' → '));
    s.execute(a);
    tick((i) => i + 1);
  }
  return (
    <Panel title="Eviction workbench" side={<small>Isolated simulation</small>}>
      <p>
        Three entries fit in this arena. Read a key to change its rank, then
        insert another.
      </p>
      <div className="toolbar">
        <select
          aria-label="Eviction policy"
          defaultValue={s.policy}
          onChange={(e) => {
            s.policy = e.target.value;
            tick((i) => i + 1);
          }}
        >
          {['lru', 'lfu', 'fifo'].map((x) => (
            <option key={x}>{x}</option>
          ))}
        </select>
        <button
          onClick={() =>
            act(['SET', String.fromCharCode(65 + (s.tick % 26)) + s.tick, '1'])
          }
        >
          Insert key
        </button>
      </div>
      <div className="arena">
        {[...s.rows].map(([k, e]) => (
          <article key={k}>
            <h2>{k}</h2>
            <p>
              {e.frequency} accesses · tick {e.touched}
            </p>
            <button onClick={() => act(['GET', k])}>Read</button>{' '}
            <button onClick={() => act(['EXPIRE', k, '5'])}>
              {e.expires
                ? Math.ceil((e.expires - Date.now()) / 1000) + ' s'
                : 'Set TTL'}
            </button>
          </article>
        ))}
      </div>
      <p>Before · {before || 'No operation yet'}</p>
      <p>Victim · {s.lastEvicted.join(', ') || 'None'}</p>
      <p>
        {
          (
            {
              lru: 'The native engine moves each touched node to the front of a doubly linked list. Its tail is the oldest access.',
              lfu: 'The engine scans frequency counters and breaks ties using recency.',
              fifo: 'The insertion list preserves arrival order even after a read.',
            } as any
          )[s.policy]
        }
      </p>
    </Panel>
  );
}
