import { seeded } from './store';
export const demo = !(
  import.meta.env.VITE_CACHEX_MODE === 'native' ||
  location.search.includes('native')
);
export const store = seeded();
export const logs: string[] = [];
export let clientCount = 1;
// Both endpoints use the same JSON envelope. Only single commands can
// request a snapshot, so batches never need the optional admin token.
async function post(path: string, payload: string[] | string[][]) {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
    'X-CacheX': 'console',
  };
  if (path === '/api/command' && sessionStorage.adminToken)
    headers['X-Admin-Token'] = sessionStorage.adminToken;
  const response = await fetch(path, {
    method: 'POST',
    headers,
    body: JSON.stringify(payload),
  });
  const result = await response.json();
  if (result?.error) throw Error(result.error);
  return result;
}

export async function command(args: string[]) {
  const response = demo
    ? store.execute(args)
    : await post('/api/command', args);
  logs.unshift(new Date().toLocaleTimeString() + '   ' + args[0].toUpperCase());
  logs.splice(100);
  return response;
}
export async function status() {
  if (demo) {
    return store.execute(['INFO']);
  }
  const snapshot = await (await fetch('/api/status')).json();
  clientCount = snapshot.clients;
  logs.splice(0, logs.length, ...snapshot.logs);
  return snapshot.info;
}

// HTTP requests have no persistent session. Keep MULTI local until EXEC.
let pending: string[][] | null = null;
export async function terminalCommand(args: string[]) {
  const verb = args[0]?.toUpperCase();
  if (['MULTI', 'EXEC', 'DISCARD'].includes(verb) && args.length !== 1)
    throw Error('Unexpected arguments');
  if (verb === 'MULTI') {
    if (pending) throw Error('Transaction already open');
    pending = [];
    return 'OK';
  }
  if (verb === 'EXEC' || verb === 'DISCARD') {
    if (!pending) throw Error('MULTI required');
    const batch = pending;
    pending = null;
    if (verb === 'DISCARD') return 'OK';
    if (demo)
      return batch.map((args) => {
        try {
          return store.execute(args);
        } catch (e) {
          return { error: String(e) };
        }
      });
    return post('/api/batch', batch);
  }
  if (pending) {
    if (pending.length >= 1024) throw Error('Batch too large');
    pending.push(args);
    return 'QUEUED';
  }
  return command(args);
}
