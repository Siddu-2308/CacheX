import React from 'react';
import { useEffect, useState } from 'react';
import { command, demo, store } from './client';
import { words } from './store';
import { display } from './format';
import Panel from './Panel';
export default function Explorer({
  compact = false,
  version = 0,
}: {
  compact?: boolean;
  version?: number;
}) {
  const [rows, R] = useState<any[]>([]),
    [q, Q] = useState(''),
    [filter, F] = useState('all'),
    [page, P] = useState(0),
    [edit, E] = useState<any>(null),
    [error, B] = useState('');
  async function load() {
    if (demo && store.queue) return;
    let cursor = '0',
      keys: string[] = [];
    do {
      let result = await command(['SCAN', cursor]);
      cursor = result[0];
      keys.push(...result[1]);
    } while (cursor !== '0');
    let list = await Promise.all(
      keys.map(async (k) => [
        k,
        await command(['TYPE', k]),
        await command(['TTL', k]),
      ]),
    );
    R(list.filter((x) => x[1] !== 'none'));
  }
  useEffect(() => {
    load().catch((err) => B(String(err)));
  }, [version]);
  async function inspect(k: string, t: string) {
    let a = (
      {
        string: ['GET', k],
        list: ['LRANGE', k, '0', '-1'],
        hash: ['HGETALL', k],
        set: ['SMEMBERS', k],
        zset: ['ZRANGE', k, '0', '-1'],
      } as any
    )[t];
    E({ k, t, v: display(await command(a)), original: k });
  }
  const [mutation, M] = useState('');
  const list = rows.filter(
      ([k, t]) => k.includes(q) && (filter === 'all' || filter === t),
    ),
    size = compact ? 5 : 8;
  return (
    <Panel
      title={compact ? 'Keyspace preview' : 'Stored keys'}
      side={
        compact ? (
          <a href="#key-explorer">Open explorer ↗</a>
        ) : (
          <button onClick={() => E({ k: '', t: 'string', v: '' })}>
            ＋ Create key
          </button>
        )
      }
    >
      {!compact && (
        <div className="toolbar">
          <input
            aria-label="Search keys"
            placeholder="Search by key name…"
            value={q}
            onChange={(e) => {
              Q(e.target.value);
              P(0);
            }}
          />
          <select
            aria-label="Type filter"
            value={filter}
            onChange={(e) => {
              F(e.target.value);
              P(0);
            }}
          >
            {['all', 'string', 'hash', 'list', 'set', 'zset'].map((x) => (
              <option key={x}>{x}</option>
            ))}
          </select>
          <button onClick={() => load().catch((e) => B(String(e)))}>
            Refresh
          </button>
        </div>
      )}
      <table>
        <thead>
          <tr>
            <th>Key name</th>
            <th>Data type</th>
            <th>TTL</th>
          </tr>
        </thead>
        <tbody>
          {list.slice(page * size, (page + 1) * size).map(([k, t, ttl]) => (
            <tr key={k}>
              <td>
                <button
                  className="key"
                  onClick={() => inspect(k, t).catch((e) => B(String(e)))}
                >
                  {k}
                </button>
              </td>
              <td>
                <span className={'type ' + t}>{t}</span>
              </td>
              <td>{ttl === -1 ? 'Persistent' : ttl + ' s'}</td>
            </tr>
          ))}
        </tbody>
      </table>
      {!list.length && <p>No matching keys.</p>}
      {!compact && (
        <footer>
          <button disabled={!page} onClick={() => P(page - 1)}>
            Previous
          </button>{' '}
          {page + 1} / {Math.max(1, Math.ceil(list.length / size))}{' '}
          <button
            disabled={(page + 1) * size >= list.length}
            onClick={() => P(page + 1)}
          >
            Next
          </button>
        </footer>
      )}
      {edit && (
        <div className="overlay">
          <form
            role="dialog"
            aria-label="Key details"
            onSubmit={async (e) => {
              e.preventDefault();
              try {
                if (!confirm('Save changes to ' + edit.k + '?')) return;
                if (edit.t === 'string') await command(['SET', edit.k, edit.v]);
                else {
                  let args = words(mutation),
                    op = (
                      {
                        list: 'RPUSH',
                        hash: 'HSET',
                        zset: 'ZADD',
                        set: 'SADD',
                      } as any
                    )[edit.t];
                  await command([op, edit.k, ...args]);
                  M('');
                }
                E(null);
                await load();
              } catch (err) {
                B(String(err));
              }
            }}
          >
            <h2>{edit.original ? 'Inspect key' : 'Create key'}</h2>
            <label>
              Name
              <input
                required
                readOnly={!!edit.original}
                value={edit.k}
                onChange={(e) => E({ ...edit, k: e.target.value })}
              />
            </label>
            {!edit.original && (
              <label>
                Type
                <select
                  value={edit.t}
                  onChange={(e) => E({ ...edit, t: e.target.value })}
                >
                  {['string', 'list', 'hash', 'set', 'zset'].map((x) => (
                    <option key={x}>{x}</option>
                  ))}
                </select>
              </label>
            )}
            <label>
              {edit.t} value
              <textarea
                readOnly={edit.t !== 'string'}
                value={edit.v}
                onChange={(e) => E({ ...edit, v: e.target.value })}
              />
            </label>
            {edit.t !== 'string' && (
              <label>
                {
                  (
                    {
                      list: 'Append values',
                      hash: 'Set field and value',
                      zset: 'Set score and member',
                      set: 'Add members',
                    } as any
                  )[edit.t]
                }
                <input
                  required
                  value={mutation}
                  onChange={(e) => M(e.target.value)}
                />
              </label>
            )}
            <div className="toolbar">
              <button type="button" onClick={() => E(null)}>
                Close
              </button>
              {edit.original && (
                <button
                  type="button"
                  onClick={async () => {
                    if (confirm('Delete ' + edit.k + '?'))
                      try {
                        await command(['DEL', edit.k]);
                        E(null);
                        await load();
                      } catch (e) {
                        B(String(e));
                      }
                  }}
                >
                  Delete
                </button>
              )}
              <button>Save</button>
            </div>
          </form>
        </div>
      )}
      {error && <p role="alert">{error}</p>}
    </Panel>
  );
}
