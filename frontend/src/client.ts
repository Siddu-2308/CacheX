import { seeded } from './store';
export const demo = !(
  import.meta.env.VITE_CACHEX_MODE === 'native' ||
  location.search.includes('native')
);
export const store = seeded();
export const logs: string[] = [];
export let clientCount = 1;
export async function command(a: string[]) {
  const response = demo
    ? store.execute(a)
    : await (
        await fetch('/api/command', {
          method: 'POST',
          headers: {
            'Content-Type': 'application/json',
            'X-CacheX': 'console',
            ...(sessionStorage.adminToken
              ? { 'X-Admin-Token': sessionStorage.adminToken }
              : {}),
          },
          body: JSON.stringify(a),
        })
      ).json();
  if (response?.error) throw Error(response.error);
  logs.unshift(new Date().toLocaleTimeString() + '   ' + a[0].toUpperCase());
  logs.splice(100);
  return response;
}
export async function status() {
  if (demo) {
    return store.execute(['INFO']);
  }
  const r = await (await fetch('/api/status')).json();
  clientCount = r.clients;
  logs.splice(0, logs.length, ...r.logs);
  return r.info;
}

let pending: string[][] | null = null;
export async function terminalCommand(a: string[]) {
  const c = a[0]?.toUpperCase();
  if (['MULTI', 'EXEC', 'DISCARD'].includes(c) && a.length !== 1)
    throw Error('Unexpected arguments');
  if (c === 'MULTI') {
    if (pending) throw Error('Transaction already open');
    pending = [];
    return 'OK';
  }
  if (c === 'EXEC' || c === 'DISCARD') {
    if (!pending) throw Error('MULTI required');
    const batch = pending;
    pending = null;
    if (c === 'DISCARD') return 'OK';
    if (demo)
      return batch.map((args) => {
        try {
          return store.execute(args);
        } catch (e) {
          return { error: String(e) };
        }
      });
    const result = await (
      await fetch('/api/batch', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', 'X-CacheX': 'console' },
        body: JSON.stringify(batch),
      })
    ).json();
    if (result?.error) throw Error(result.error);
    return result;
  }
  if (pending) {
    if (pending.length >= 1024) throw Error('Batch too large');
    pending.push(a);
    return 'QUEUED';
  }
  return command(a);
}
