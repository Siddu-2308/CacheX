export type Kind = 'string' | 'hash' | 'list' | 'set' | 'zset';
export type Entry = {
  type: Kind;
  value: any;
  expires: number;
  frequency: number;
  touched: number;
};
export const commands =
  'PING SET GET MGET MSET INCR DECR DEL EXISTS TYPE KEYS SCAN TTL EXPIRE PERSIST RPUSH LPUSH LRANGE HSET HGET HGETALL SADD SMEMBERS ZADD ZRANGE INFO MULTI EXEC DISCARD'.split(
    ' ',
  );
export function words(line: string) {
  const parts = line.match(/"(?:\\.|[^"\\])*"|'[^']*'|[^\s"']+/g) || [];
  if (parts.join('') !== line.replace(/\s+/g, '') && !/["']/.test(line))
    throw Error('Invalid syntax');
  if (
    (line.match(/(?<!\\)"/g) || []).length % 2 ||
    (line.match(/'/g) || []).length % 2
  )
    throw Error('Unclosed quote');
  return parts.map((x) =>
    x.startsWith('"') ? JSON.parse(x) : x.startsWith("'") ? x.slice(1, -1) : x,
  );
}
function integer(s: string) {
  if (!/^-?\d+$/.test(s) || !Number.isSafeInteger(Number(s)))
    throw Error('Expected a safe integer');
  return Number(s);
}
export class Store {
  rows = new Map<string, Entry>();
  started = Date.now();
  tick = 0;
  hits = 0;
  misses = 0;
  ops = 0;
  policy = 'lru';
  limit = 65536;
  queue: string[][] | null = null;
  lastEvicted: string[] = [];
  sweep() {
    for (const [k, e] of this.rows)
      if (e.expires && e.expires <= Date.now()) this.rows.delete(k);
  }
  size(k: string, e: Entry) {
    return 96 + new TextEncoder().encode(k + JSON.stringify(e.value)).length;
  }
  used() {
    return [...this.rows].reduce((sum, [k, e]) => sum + this.size(k, e), 0);
  }
  write(entries: Map<string, Entry>) {
    let size = this.used();
    for (const [k, e] of entries) {
      size += this.size(k, e);
      if (this.rows.has(k)) size -= this.size(k, this.rows.get(k)!);
    }
    let victims = [...this.rows].filter(([k]) => !entries.has(k));
    if (this.policy === 'lru')
      victims.sort((a, b) => a[1].touched - b[1].touched);
    if (this.policy === 'lfu')
      victims.sort(
        (a, b) =>
          a[1].frequency - b[1].frequency || a[1].touched - b[1].touched,
      );
    const remove: string[] = [];
    for (const [k, e] of victims) {
      if (size <= this.limit || this.policy === 'noeviction') break;
      size -= this.size(k, e);
      remove.push(k);
    }
    if (size > this.limit) throw Error('Memory limit exceeded');
    this.lastEvicted = remove;
    remove.forEach((k) => this.rows.delete(k));
    entries.forEach((e, k) => this.rows.set(k, e));
  }
  execute(a: string[]): any {
    this.sweep();
    const [raw, k, ...args] = a,
      c = raw?.toUpperCase(),
      e = this.rows.get(k);
    const valid = (ok: boolean) => {
      if (!ok) throw Error('Wrong argument count for ' + c);
    };
    if (['MULTI', 'EXEC', 'DISCARD'].includes(c)) {
      valid(a.length === 1);
      if (c === 'MULTI') {
        if (this.queue) throw Error('Transaction already open');
        this.queue = [];
        return 'OK';
      }
      if (!this.queue) throw Error('MULTI required');
      const q = this.queue;
      this.queue = null;
      return c === 'DISCARD'
        ? 'OK'
        : q.map((x) => {
            try {
              return this.execute(x);
            } catch (err) {
              return { error: String(err) };
            }
          });
    }
    if (this.queue) {
      this.queue.push(a);
      return 'QUEUED';
    }
    if (c === 'INFO') {
      valid(a.length === 1);
      return [
        this.rows.size,
        this.used(),
        this.limit,
        this.policy,
        this.hits,
        this.misses,
        this.ops,
        Math.floor((Date.now() - this.started) / 1000),
      ];
    }
    this.ops++;
    if (c === 'PING') {
      valid(a.length === 1);
      return 'PONG';
    }
    valid(a.length >= 2);
    const read = (type: Kind) => {
      if (e && e.type !== type) throw Error('Wrong value type');
      if (e) {
        e.frequency++;
        e.touched = ++this.tick;
      }
      return e?.value;
    };
    const entry = (type: Kind, value: any, old = e) => ({
      type,
      value,
      expires: old?.expires || 0,
      frequency: (old?.frequency || 0) + 1,
      touched: ++this.tick,
    });
    const put = (type: Kind, value: any) =>
      this.write(new Map([[k, entry(type, value)]]));
    switch (c) {
      case 'SET':
      case 'MSET': {
        valid(
          a.length >= 3 &&
            a.length % 2 === 1 &&
            (c === 'MSET' || a.length === 3),
        );
        let updates = new Map();
        for (let i = 1; i < a.length; i += 2)
          updates.set(a[i], {
            ...entry('string', a[i + 1], this.rows.get(a[i])),
            expires: 0,
          });
        this.write(updates);
        return 'OK';
      }
      case 'GET':
        valid(!args.length);
        e ? this.hits++ : this.misses++;
        return read('string') ?? null;
      case 'MGET':
        return a.slice(1).map((key) => {
          const v = this.rows.get(key);
          if (v) {
            v.frequency++;
            v.touched = ++this.tick;
          }
          return v?.type === 'string' ? v.value : null;
        });
      case 'DEL':
        return a.slice(1).filter((key) => this.rows.delete(key)).length;
      case 'EXISTS':
        return a.slice(1).filter((key) => this.rows.has(key)).length;
      case 'TYPE':
        valid(!args.length);
        return e?.type || 'none';
      case 'TTL':
        valid(!args.length);
        return !e
          ? -2
          : e.expires
            ? Math.ceil((e.expires - Date.now()) / 1000)
            : -1;
      case 'PERSIST':
        valid(!args.length);
        if (!e?.expires) return 0;
        e.expires = 0;
        return 1;
      case 'EXPIRE': {
        valid(args.length === 1);
        let n = integer(args[0]);
        if (!e) return 0;
        if (n <= 0) this.rows.delete(k);
        else e.expires = Date.now() + n * 1000;
        return 1;
      }
      case 'INCR':
      case 'DECR': {
        valid(!args.length);
        let n = integer(read('string') ?? '0') + (c === 'INCR' ? 1 : -1);
        integer(String(n));
        put('string', String(n));
        return n;
      }
      case 'SCAN': {
        valid(!args.length);
        let i = integer(k);
        if (i < 0) throw Error('Negative cursor');
        let keys = [...this.rows.keys()].sort();
        return [
          String(i + 32 < keys.length ? i + 32 : 0),
          keys.slice(i, i + 32),
        ];
      }
      case 'KEYS': {
        valid(!args.length);
        const re = new RegExp(
          '^' +
            Array.from(k, (ch) =>
              ch === '*'
                ? '.*'
                : ch === '?'
                  ? '.'
                  : '\\u{' + ch.codePointAt(0)!.toString(16) + '}',
            ).join('') +
            '$',
          'u',
        );
        return [...this.rows.keys()].filter((x) => re.test(x)).sort();
      }
      case 'LPUSH':
      case 'RPUSH': {
        valid(!!args.length);
        let list = read('list') || [];
        let v =
          c === 'LPUSH' ? [...args.reverse(), ...list] : [...list, ...args];
        put('list', v);
        return v.length;
      }
      case 'LRANGE':
      case 'ZRANGE': {
        valid(args.length === 2);
        let list =
          c === 'LRANGE'
            ? read('list') || []
            : Object.entries(read('zset') || {})
                .sort(
                  ([a, x], [b, y]) => Number(x) - Number(y) || (a < b ? -1 : 1),
                )
                .map((x) => x[0]);
        let end = integer(args[1]);
        return list.slice(integer(args[0]), end === -1 ? undefined : end + 1);
      }
      case 'HSET':
      case 'ZADD': {
        valid(args.length === 2);
        let type: Kind = c === 'HSET' ? 'hash' : 'zset',
          v = read(type) || {},
          field = c === 'HSET' ? args[0] : args[1],
          value = c === 'HSET' ? args[1] : integer(args[0]);
        put(type, { ...v, [field]: value });
        return Number(!Object.hasOwn(v, field));
      }
      case 'HGET': {
        valid(args.length === 1);
        let v = read('hash') || {};
        return Object.hasOwn(v, args[0]) ? v[args[0]] : null;
      }
      case 'HGETALL':
        valid(!args.length);
        return Object.entries(read('hash') || {}).flat();
      case 'SADD': {
        valid(!!args.length);
        let old = read('set') || [],
          v = [...new Set([...old, ...args])];
        put('set', v);
        return v.length - old.length;
      }
      case 'SMEMBERS':
        valid(!args.length);
        return read('set') || [];
      default:
        throw Error('Unknown command ' + c);
    }
  }
}
export function seeded() {
  const s = new Store();
  for (const [k, v] of Object.entries({
    'app:region': 'ap-south-1',
    'metrics:requests': '128',
    'config:release': 'v1.0',
    'session:atlas': 'online',
    'cache:homepage': 'warm',
    'user:ada': 'Ada Lovelace',
    'job:sync': 'complete',
  }))
    s.execute(['SET', k, v]);
  for (const a of [
    ['HSET', 'service:api', 'region', 'Mumbai'],
    ['RPUSH', 'queue:ingest', 'events', 'sessions', 'metrics'],
    ['SADD', 'tags:runtime', 'edge', 'worker'],
    ['ZADD', 'rank:workers', '92', 'worker-01'],
    ['EXPIRE', 'session:atlas', '300'],
  ])
    s.execute(a);
  return s;
}
