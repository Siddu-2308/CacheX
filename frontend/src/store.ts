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
  // Small browser datasets use a linear sweep. The native engine uses a heap.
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
  private evictionCandidates(entries: Map<string, Entry>) {
    // Map iteration already gives FIFO order. LFU ties go to the oldest touch.
    const victims = [...this.rows].filter(([k]) => !entries.has(k));
    if (this.policy === 'lru')
      victims.sort((a, b) => a[1].touched - b[1].touched);
    if (this.policy === 'lfu')
      victims.sort(
        (a, b) =>
          a[1].frequency - b[1].frequency || a[1].touched - b[1].touched,
      );
    return victims;
  }
  write(entries: Map<string, Entry>) {
    let size = this.used();
    for (const [k, e] of entries) {
      size += this.size(k, e);
      if (this.rows.has(k)) size -= this.size(k, this.rows.get(k)!);
    }
    // Decide whether the entire update fits before removing a single key.
    const victims =
      size > this.limit && this.policy !== 'noeviction'
        ? this.evictionCandidates(entries)
        : [];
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
  private transaction(verb: string) {
    if (verb === 'MULTI') {
      if (this.queue) throw Error('Transaction already open');
      this.queue = [];
      return 'OK';
    }
    if (!this.queue) throw Error('MULTI required');
    const batch = this.queue;
    this.queue = null;
    return verb === 'DISCARD'
      ? 'OK'
      : batch.map((x) => {
          try {
            return this.execute(x);
          } catch (err) {
            return { error: String(err) };
          }
        });
  }
  private scan(cursor: string) {
    const offset = integer(cursor);
    if (offset < 0) throw Error('Negative cursor');
    const keys = [...this.rows.keys()].sort();
    const end = offset + 32;
    return [String(end < keys.length ? end : 0), keys.slice(offset, end)];
  }

  private matchKeys(pattern: string) {
    // Only * and ? are wildcards. Escape every other character as a literal.
    const pieces = Array.from(pattern, (character) => {
      if (character === '*') return '.*';
      if (character === '?') return '.';
      return '\\u{' + character.codePointAt(0)!.toString(16) + '}';
    });
    const matcher = new RegExp('^' + pieces.join('') + '$', 'u');
    return [...this.rows.keys()].filter((key) => matcher.test(key)).sort();
  }

  execute(input: string[]): any {
    this.sweep();
    const [raw, key, ...args] = input,
      verb = raw?.toUpperCase(),
      entryData = this.rows.get(key);
    const valid = (ok: boolean) => {
      if (!ok) throw Error('Wrong argument count for ' + verb);
    };
    if (['MULTI', 'EXEC', 'DISCARD'].includes(verb)) {
      valid(input.length === 1);
      return this.transaction(verb);
    }
    if (this.queue) {
      this.queue.push(input);
      return 'QUEUED';
    }
    if (verb === 'INFO') {
      valid(input.length === 1);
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
    if (verb === 'PING') {
      valid(input.length === 1);
      return 'PONG';
    }
    valid(input.length >= 2);
    const read = (type: Kind) => {
      if (entryData && entryData.type !== type) throw Error('Wrong value type');
      if (entryData) {
        entryData.frequency++;
        entryData.touched = ++this.tick;
      }
      return entryData?.value;
    };
    const entry = (type: Kind, value: any, old = entryData) => ({
      type,
      value,
      expires: old?.expires || 0,
      frequency: (old?.frequency || 0) + 1,
      touched: ++this.tick,
    });
    const put = (type: Kind, value: any) =>
      this.write(new Map([[key, entry(type, value)]]));
    switch (verb) {
      case 'SET':
      case 'MSET': {
        valid(
          input.length >= 3 &&
            input.length % 2 === 1 &&
            (verb === 'MSET' || input.length === 3),
        );
        let updates = new Map();
        for (let i = 1; i < input.length; i += 2)
          updates.set(input[i], {
            ...entry('string', input[i + 1], this.rows.get(input[i])),
            expires: 0,
          });
        this.write(updates);
        return 'OK';
      }
      case 'GET':
        valid(!args.length);
        entryData ? this.hits++ : this.misses++;
        return read('string') ?? null;
      case 'MGET':
        return input.slice(1).map((key) => {
          const v = this.rows.get(key);
          if (v) {
            v.frequency++;
            v.touched = ++this.tick;
          }
          return v?.type === 'string' ? v.value : null;
        });
      case 'DEL':
        return input.slice(1).filter((key) => this.rows.delete(key)).length;
      case 'EXISTS':
        return input.slice(1).filter((key) => this.rows.has(key)).length;
      case 'TYPE':
        valid(!args.length);
        return entryData?.type || 'none';
      case 'TTL':
        valid(!args.length);
        return !entryData
          ? -2
          : entryData.expires
            ? Math.ceil((entryData.expires - Date.now()) / 1000)
            : -1;
      case 'PERSIST':
        valid(!args.length);
        if (!entryData?.expires) return 0;
        entryData.expires = 0;
        return 1;
      case 'EXPIRE': {
        valid(args.length === 1);
        let n = integer(args[0]);
        if (!entryData) return 0;
        if (n <= 0) this.rows.delete(key);
        else entryData.expires = Date.now() + n * 1000;
        return 1;
      }
      case 'INCR':
      case 'DECR': {
        valid(!args.length);
        let n = integer(read('string') ?? '0') + (verb === 'INCR' ? 1 : -1);
        integer(String(n));
        put('string', String(n));
        return n;
      }
      case 'SCAN':
        valid(!args.length);
        return this.scan(key);
      case 'KEYS':
        valid(!args.length);
        return this.matchKeys(key);
      case 'LPUSH':
      case 'RPUSH': {
        valid(!!args.length);
        let list = read('list') || [];
        let v =
          verb === 'LPUSH' ? [...args.reverse(), ...list] : [...list, ...args];
        put('list', v);
        return v.length;
      }
      case 'LRANGE':
      case 'ZRANGE': {
        valid(args.length === 2);
        let list =
          verb === 'LRANGE'
            ? read('list') || []
            : Object.entries(read('zset') || {})
                .sort(
                  ([left, leftScore], [right, rightScore]) =>
                    Number(leftScore) - Number(rightScore) ||
                    (left < right ? -1 : 1),
                )
                .map((x) => x[0]);
        let end = integer(args[1]);
        return list.slice(integer(args[0]), end === -1 ? undefined : end + 1);
      }
      case 'HSET':
      case 'ZADD': {
        valid(args.length === 2);
        let type: Kind = verb === 'HSET' ? 'hash' : 'zset',
          v = read(type) || {},
          field = verb === 'HSET' ? args[0] : args[1],
          value = verb === 'HSET' ? args[1] : integer(args[0]);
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
        throw Error('Unknown command ' + verb);
    }
  }
}
export function seeded() {
  const s = new Store();
  for (const [key, v] of Object.entries({
    'app:region': 'ap-south-1',
    'metrics:requests': '128',
    'config:release': 'v1.0',
    'session:atlas': 'online',
    'cache:homepage': 'warm',
    'user:ada': 'Ada Lovelace',
    'job:sync': 'complete',
  }))
    s.execute(['SET', key, v]);
  for (const input of [
    ['HSET', 'service:api', 'region', 'Mumbai'],
    ['RPUSH', 'queue:ingest', 'events', 'sessions', 'metrics'],
    ['SADD', 'tags:runtime', 'edge', 'worker'],
    ['ZADD', 'rank:workers', '92', 'worker-01'],
    ['EXPIRE', 'session:atlas', '300'],
  ])
    s.execute(input);
  return s;
}
