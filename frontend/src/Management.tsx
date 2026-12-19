import React from 'react';
import { useState } from 'react';
import { demo, command, logs, clientCount, store } from './client';
import { fmt } from './format';
import Panel from './Panel';
export default function Management({ info }: any) {
  const [msg, setMsg] = useState('');
  return (
    <>
      <Panel title="Instance configuration">
        <dl>
          {Object.entries({
            Runtime: demo ? 'Browser simulator' : 'C++20 / POSIX',
            'Eviction policy': info[3],
            'Estimated budget': fmt(info[2]) + ' B',
            Connections: clientCount,
            Persistence: demo
              ? 'Manual browser checkpoint'
              : 'Synchronous AOF · 60 s checkpoints',
          }).map(([k, v]) => (
            <React.Fragment key={k}>
              <dt>{k}</dt>
              <dd>{v as any}</dd>
            </React.Fragment>
          ))}
        </dl>
        {!demo && (
          <label>
            Admin token
            <input
              type="password"
              onChange={(e) => (sessionStorage.adminToken = e.target.value)}
            />
          </label>
        )}
        <button
          onClick={async () => {
            try {
              if (!confirm('Write a new checkpoint?')) return;
              if (demo)
                localStorage.setItem(
                  'cachex-checkpoint',
                  JSON.stringify([...store.rows]),
                );
              else await command(['SNAPSHOT']);
              setMsg('Snapshot saved');
            } catch (e) {
              setMsg(String(e));
            }
          }}
        >
          Create snapshot
        </button>
        {demo && (
          <button
            onClick={() => {
              if (confirm('Restore the saved browser checkpoint?'))
                try {
                  const data = localStorage.getItem('cachex-checkpoint');
                  if (!data) throw Error('No checkpoint saved');
                  store.rows = new Map(JSON.parse(data));
                  // Future touches must sort after every restored access.
                  store.tick = Math.max(
                    store.tick,
                    ...[...store.rows.values()].map((e) => e.touched),
                  );
                  store.sweep();
                  setMsg('Restored');
                } catch (e) {
                  setMsg(String(e));
                }
            }}
          >
            Restore
          </button>
        )}{' '}
        <output>{msg}</output>
      </Panel>
      <Panel title="Console activity">
        <pre>{logs.slice(0, 12).join('\n') || 'No commands recorded'}</pre>
      </Panel>
    </>
  );
}
