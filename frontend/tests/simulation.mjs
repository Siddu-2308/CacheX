import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { transformWithEsbuild } from 'vite';

// Use the same TypeScript transform as the console, including on distro Node builds.
const source = await readFile(new URL('../src/store.ts', import.meta.url), 'utf8');
const { code } = await transformWithEsbuild(source, 'store.ts', {format:'esm'});
const { Store, seeded, words } = await import('data:text/javascript;base64,'+Buffer.from(code).toString('base64'));

const db = seeded();
assert.deepEqual(words('SET greeting "hello world"'), [
  'SET',
  'greeting',
  'hello world',
]);
assert.throws(() => words('SET greeting "hello'));
for (const args of [['MULTI'], ['MSET', 'a', '4', 'b', '5'], ['INCR', 'a']])
  db.execute(args);
assert.deepEqual(db.execute(['EXEC']), ['OK', 5]);
assert.deepEqual(db.execute(['MGET', 'a', 'missing']), ['5', null]);
assert.deepEqual(db.execute(['LRANGE', 'queue:ingest', '0', '-1']), [
  'events',
  'sessions',
  'metrics',
]);
assert.equal(db.execute(['HGET', 'service:api', 'region']), 'Mumbai');
assert.deepEqual(db.execute(['SMEMBERS', 'tags:runtime']), ['edge', 'worker']);
assert.deepEqual(db.execute(['ZRANGE', 'rank:workers', '0', '-1']), [
  'worker-01',
]);
assert.throws(() => db.execute(['GET', 'queue:ingest']));
for (const policy of ['lru', 'lfu', 'fifo', 'noeviction']) {
  const s = new Store();
  s.limit = 200;
  s.policy = policy;
  for (const k of ['A', 'B']) s.execute(['SET', k, '1']);
  s.execute(['GET', 'A']);
  if (policy === 'noeviction')
    assert.throws(() => s.execute(['SET', 'C', '1']));
  else {
    s.execute(['SET', 'C', '1']);
    assert.deepEqual(s.lastEvicted, [policy === 'fifo' ? 'A' : 'B']);
  }
}
// A literal dot must not match an arbitrary character in a glob.
const pages = new Store();
for (let index = 0; index < 33; index++)
  pages.execute(['SET', 'key.' + (100 + index), 'v']);
pages.execute(['SET', 'keyX100', 'v']);
assert.deepEqual(pages.execute(['KEYS', 'key.10?']).length, 10);
assert.equal(pages.execute(['SCAN', '0'])[0], '32');
assert.deepEqual(pages.execute(['SCAN', '32']), ['0', ['key.132', 'keyX100']]);
assert.throws(() => pages.execute(['SCAN', '-1']));
pages.execute(['MULTI']);
pages.execute(['SET', 'key.100', 'changed']);
pages.execute(['DISCARD']);
assert.equal(pages.execute(['GET', 'key.100']), 'v');

const clock = Date.now;
try {
  let time = clock();
  Date.now = () => time;
  db.execute(['SET', 'expiring', '1']);
  db.execute(['EXPIRE', 'expiring', '1']);
  time += 1500;
  assert.equal(db.execute(['TTL', 'expiring']), -2);
} finally {
  Date.now = clock;
}
console.log(
  'Browser simulator command, transaction, clock and policy checks passed',
);
