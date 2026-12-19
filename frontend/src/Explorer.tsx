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
  const [rows, setRows] = useState<any[]>([]),
    [query, setQuery] = useState(''),
    [filter, setFilter] = useState('all'),
    [page, setPage] = useState(0),
    [edit, setEdit] = useState<any>(null),
    [error, setError] = useState('');
  // A cursor of zero ends the scan. A key can expire before TYPE arrives.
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
      keys.map(async (key) => [
        key,
        await command(['TYPE', key]),
        await command(['TTL', key]),
      ]),
    );
    setRows(list.filter((x) => x[1] !== 'none'));
  }
  useEffect(() => {
    load().catch((err) => setError(String(err)));
  }, [version]);
  async function inspect(key: string, type: string) {
    const readCommand = (
      {
        string: ['GET', key],
        list: ['LRANGE', key, '0', '-1'],
        hash: ['HGETALL', key],
        set: ['SMEMBERS', key],
        zset: ['ZRANGE', key, '0', '-1'],
      } as any
    )[type];
    setEdit({
      key,
      type,
      value: display(await command(readCommand)),
      original: key,
    });
  }
  const [mutation, setMutation] = useState('');
  const list = rows.filter(
      ([key, type]) =>
        key.includes(query) && (filter === 'all' || filter === type),
    ),
    size = compact ? 5 : 8;
  async function saveChanges(e: React.FormEvent) {
    e.preventDefault();
    try {
      if (!confirm('Save changes to ' + edit.key + '?')) return;
      if (edit.type === 'string') await command(['SET', edit.key, edit.value]);
      else {
        let args = words(mutation),
          op = (
            {
              list: 'RPUSH',
              hash: 'HSET',
              zset: 'ZADD',
              set: 'SADD',
            } as any
          )[edit.type];
        await command([op, edit.key, ...args]);
        setMutation('');
      }
      setEdit(null);
      await load();
    } catch (err) {
      setError(String(err));
    }
  }
  return (
    <Panel
      title={compact ? 'Keyspace preview' : 'Stored keys'}
      side={
        compact ? (
          <a href="#key-explorer">Open explorer ↗</a>
        ) : (
          <button
            onClick={() => setEdit({ key: '', type: 'string', value: '' })}
          >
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
            value={query}
            onChange={(e) => {
              setQuery(e.target.value);
              setPage(0);
            }}
          />
          <select
            aria-label="Type filter"
            value={filter}
            onChange={(e) => {
              setFilter(e.target.value);
              setPage(0);
            }}
          >
            {['all', 'string', 'hash', 'list', 'set', 'zset'].map((x) => (
              <option key={x}>{x}</option>
            ))}
          </select>
          <button onClick={() => load().catch((e) => setError(String(e)))}>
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
          {list
            .slice(page * size, (page + 1) * size)
            .map(([key, type, ttl]) => (
              <tr key={key}>
                <td>
                  <button
                    className="key"
                    onClick={() =>
                      inspect(key, type).catch((e) => setError(String(e)))
                    }
                  >
                    {key}
                  </button>
                </td>
                <td>
                  <span className={'type ' + type}>{type}</span>
                </td>
                <td>{ttl === -1 ? 'Persistent' : ttl + ' s'}</td>
              </tr>
            ))}
        </tbody>
      </table>
      {!list.length && <p>No matching keys.</p>}
      {!compact && (
        <footer>
          <button disabled={!page} onClick={() => setPage(page - 1)}>
            Previous
          </button>{' '}
          {page + 1} / {Math.max(1, Math.ceil(list.length / size))}{' '}
          <button
            disabled={(page + 1) * size >= list.length}
            onClick={() => setPage(page + 1)}
          >
            Next
          </button>
        </footer>
      )}
      {edit && (
        <div className="overlay">
          <form role="dialog" aria-label="Key details" onSubmit={saveChanges}>
            <h2>{edit.original ? 'Inspect key' : 'Create key'}</h2>
            <label>
              Name
              <input
                required
                readOnly={!!edit.original}
                value={edit.key}
                onChange={(e) => setEdit({ ...edit, key: e.target.value })}
              />
            </label>
            {!edit.original && (
              <label>
                Type
                <select
                  value={edit.type}
                  onChange={(e) => setEdit({ ...edit, type: e.target.value })}
                >
                  {['string', 'list', 'hash', 'set', 'zset'].map((x) => (
                    <option key={x}>{x}</option>
                  ))}
                </select>
              </label>
            )}
            <label>
              {edit.type} value
              <textarea
                readOnly={edit.type !== 'string'}
                value={edit.value}
                onChange={(e) => setEdit({ ...edit, value: e.target.value })}
              />
            </label>
            {edit.type !== 'string' && (
              <label>
                {
                  (
                    {
                      list: 'Append values',
                      hash: 'Set field and value',
                      zset: 'Set score and member',
                      set: 'Add members',
                    } as any
                  )[edit.type]
                }
                <input
                  required
                  value={mutation}
                  onChange={(e) => setMutation(e.target.value)}
                />
              </label>
            )}
            <div className="toolbar">
              <button type="button" onClick={() => setEdit(null)}>
                Close
              </button>
              {edit.original && (
                <button
                  type="button"
                  onClick={async () => {
                    if (confirm('Delete ' + edit.key + '?'))
                      try {
                        await command(['DEL', edit.key]);
                        setEdit(null);
                        await load();
                      } catch (e) {
                        setError(String(e));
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
