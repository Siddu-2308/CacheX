import React from 'react';
import { useState, useEffect } from 'react';
import { Store } from './store';
import Panel from './Panel';
export default function Visualizer() {
  const [arena] = useState(() => {
      let arena = new Store();
      arena.limit = 310;
      ['A', 'B', 'C'].forEach((k) => arena.execute(['SET', k, '1']));
      return arena;
    }),
    [before, setBefore] = useState(''),
    [, tick] = useState(0);
  useEffect(() => {
    let id = setInterval(() => {
      arena.sweep();
      tick((i) => i + 1);
    }, 250);
    return () => clearInterval(id);
  }, []);
  function act(a: string[]) {
    setBefore([...arena.rows.keys()].join(' → '));
    arena.execute(a);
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
          defaultValue={arena.policy}
          onChange={(e) => {
            arena.policy = e.target.value;
            tick((i) => i + 1);
          }}
        >
          {['lru', 'lfu', 'fifo'].map((x) => (
            <option key={x}>{x}</option>
          ))}
        </select>
        <button
          onClick={() =>
            act([
              'SET',
              String.fromCharCode(65 + (arena.tick % 26)) + arena.tick,
              '1',
            ])
          }
        >
          Insert key
        </button>
      </div>
      <div className="arena">
        {[...arena.rows].map(([k, e]) => (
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
      <p>Victim · {arena.lastEvicted.join(', ') || 'None'}</p>
      <p>
        {
          (
            {
              lru: 'The native engine moves each touched node to the front of a doubly linked list. Its tail is the oldest access.',
              lfu: 'The engine scans frequency counters and breaks ties using recency.',
              fifo: 'The insertion list preserves arrival order even after a read.',
            } as any
          )[arena.policy]
        }
      </p>
    </Panel>
  );
}
