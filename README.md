<p align="center"><img src="docs/cachex-violet-banner.svg" width="100%" alt="CacheX in-memory database"></p>
<h1 align="center">CacheX — A High-Performance In-Memory Database</h1>
<p align="center">Store data in memory, control when keys expire, and recover saved values after a restart.</p>
<p align="center">
<img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-254963">
<img alt="Protocol" src="https://img.shields.io/badge/protocol-RESP_subset-225a51">
<img alt="React and TypeScript" src="https://img.shields.io/badge/console-React_%2B_TypeScript-354767">
<img alt="Build" src="https://img.shields.io/badge/build-CMake-355269">
<img alt="License" src="https://img.shields.io/badge/license-MIT-28634e">
</p>
<p align="center"><a href="https://siddu-2308.github.io/CacheX/"><strong>Live demo</strong></a> · <a href="docs/DEMO.md">Demo guide</a> · <a href="#quick-start">Quick start</a> · <a href="docs/ARCHITECTURE.md">Engine internals</a> · <a href="docs/LEARNING_PATH.md">Study guide</a></p>

**CacheX is a Redis-inspired, in-memory key-value database built from scratch in C++20.** Applications can use it to keep frequently requested data close at hand. For example, a storefront can cache a product name for 60 seconds, serve repeated requests from memory, and fetch a fresh copy from its primary database when the key expires.

The engine stores strings, lists, hashes, sets and sorted sets. When memory runs low, it can evict keys by recency, frequency or insertion order, or reject new writes. The native server uses a write-ahead log and periodic snapshots to recover data after a restart.

## Try it in your browser

Open the [live demo](https://siddu-2308.github.io/CacheX/), select **Command terminal**, and run each line separately.

```text
SET product:42 "Travel mug"
EXPIRE product:42 60
GET product:42
TTL product:42
```

`GET` returns `Travel mug`. Run `TTL` again to see the remaining seconds decrease. After the deadline, `GET` returns `null`. To see how CacheX chooses a key to remove when space runs out, open **Algorithm visualizer**, read key A, then select **Insert key**.

The hosted demo uses a TypeScript simulation with editable sample data. Its performance measurements come from your browser. The Docker setup below connects the same dashboard to the native C++ server.

[![CacheX dashboard showing key count, memory usage, cache hit ratio and latency](docs/screenshots/overview.png)](https://siddu-2308.github.io/CacheX/)

[Mobile screenshot](docs/screenshots/mobile.png) · [Demo walkthrough](docs/DEMO.md) · [Offline demo](docs/cachex-demo.html) (open the file locally)

## Quick start

From the repository root, start the native server and dashboard with Docker Compose.

```sh
docker compose up --build
```

Open **http://127.0.0.1:6380/**. Compose publishes one loopback port for the console, HTTP API and RESP clients. Data persists in a named volume. Stop the service with `docker compose down`. For manual snapshots across the Docker bridge, set a random `CACHEX_ADMIN_TOKEN` in .env before startup and enter it in Server management. Automatic snapshots run every minute.

### Native Ubuntu build

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake libboost-dev nlohmann-json3-dev python3
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release
cmake --build build-native --parallel 2
ctest --test-dir build-native --output-on-failure
./build-native/cachex-server
```

The default listener is 127.0.0.1:6380. A Redis CLI can connect using `redis-cli -p 6380` and the commands below. The included `cachex-cli` runs a separate ephemeral engine inside its own process.

To serve the dashboard from the native binary, build its assets from the repository root using Node 22.12+.

```sh
cd frontend
npm ci
VITE_CACHEX_MODE=native npm run build
cd ..
./build-native/cachex-server
```

## Features and verification

| Capability | Implementation | Verification |
|---|---|---|
| Typed values | Strings, lists, field maps, sets, integer-scored sorted sets | Native CTest and browser-store checks |
| Expiration | Lazy and active heap sweeps, renewal validation, PERSIST | Real-time expiry and superseded-deadline tests |
| Bounded cache | Staged multi-key admission, LRU, LFU, FIFO, noeviction | Policy-specific victim and failed-write assertions |
| Concurrency | Fixed worker pool, bounded socket queue, engine lock, session-scoped transactions | 8,000 contended increments; fragmented frames and repeated disconnects |
| Persistence | Synchronized write-ahead AOF, atomic checkpoints, complete-frame replay | Child process exit, snapshot recovery and torn-tail repair |
| HTTP | Boost.Beast, JSON commands, batches and local/token-gated snapshot | HTTP command, batch and access checks over connected sockets |
| Console | Overview, explorer, terminal, eviction workbench, workload lab, server management | Production build, simulator checks and Chromium desktop/mobile walkthrough |
| Packaging | Multi-stage Docker, loopback Compose, GitHub Actions and Pages | [Compose startup, dashboard operations and persistence across container recreation](https://github.com/Siddu-2308/CacheX/actions/runs/50435713770) · [Pages deployment](https://github.com/Siddu-2308/CacheX/actions/runs/50435713763) |

## Architecture

TCP clients and the native dashboard share a worker pool and a database. The embedded CLI runs its own engine in a separate process.

```mermaid
flowchart LR
    A[RESP client] --> P[Bounded worker pool]
    B[Native React console] --> P
    P --> E[C++ engine]
    C[Embedded CLI] --> L[Separate in-memory engine]
    E --> T[Typed keyspace and indexes]
    E --> J[Write-ahead journal]
    T --> S[Snapshot]
    D[Pages React console] --> M[Browser simulation]
```

## Command reference

| Family | Supported forms |
|---|---|
| Strings | SET key value · GET key · MSET key value [key value …] · MGET key [key …] · INCR key · DECR key |
| Keyspace | DEL key [key …] · EXISTS key [key …] · KEYS pattern · SCAN cursor · TYPE key |
| Expiration | EXPIRE key seconds · TTL key · PERSIST key |
| Lists | LPUSH key value [value …] · RPUSH key value [value …] · LRANGE key start end |
| Hash maps | HSET key field value · HGET key field · HGETALL key |
| Sets | SADD key member [member …] · SMEMBERS key |
| Sorted sets | ZADD key integer-score member · ZRANGE key start end |
| Sessions | MULTI · EXEC · DISCARD · PING · INFO |

SCAN starts at 0 and ends when the returned cursor is 0. Range endpoints are inclusive. INFO returns key count, estimated bytes, limit, policy, GET hits, GET misses, executed command count and uptime seconds. SNAPSHOT is a separate gated HTTP operation. EXEC serializes the batch; per-command errors appear in its reply and successful members keep their effects.

```text
MULTI
HSET service:api region Mumbai
ZADD latency:rank 12 worker-a
EXPIRE service:api 60
EXEC
ZRANGE latency:rank 0 -1
```

## Performance

On an i7-13650HX, a GCC 15.2 release build measured **2.96 million ops/s** with one caller and **1.13 million ops/s** with four contending callers. The workload used 1,024 prefilled keys, 80% reads and in-process dispatch with persistence disabled. These numbers describe the microbenchmark only. [Hardware, latency percentiles and reproduction](docs/BENCHMARKS.md)

## Configuration

| Variable | Default | Meaning |
|---|---|---|
| CACHEX_BYTES | 67108864 | Estimated resident key/value budget in bytes |
| CACHEX_POLICY | lru | lru, lfu, fifo or noeviction |
| CACHEX_WORKERS / CACHEX_TIMEOUT | 8 / 15 | Worker count and per-socket I/O timeout in seconds |
| CACHEX_BIND / CACHEX_PORT | 127.0.0.1 / 6380 | Native listen address; Compose publishes only to host loopback |
| CACHEX_DATA / CACHEX_WEB | data / frontend/dist | Durable files and static web assets |
| CACHEX_ADMIN_TOKEN | unset | Optional secret for non-loopback administrative snapshot requests |

Keep policy and capacity consistent when reopening a database. Ordinary RESP data operations assume a trusted local environment. The service has no TLS, replication, remote-user access control or cluster protocol.

## Project map

```text
include/cachex/        Public engine, session and socket interfaces
src/engine/           Values, dispatch, memory admission, eviction and deadlines
src/commands/         Session-scoped transaction queue
src/networking/       Listener, worker pool and RESP parser
src/persistence/      Journal, checkpoint and recovery
src/api/  src/cli/    HTTP and embedded command-line adapters
frontend/             React console, browser store and Playwright tests
tests/                Unit, integration and native benchmark executables
scripts/               Live network smoke test
docs/                  Architecture, benchmark methodology and learning material
.github/workflows/     Native checks, containers and Pages deployment
```

## Tests

```sh
ctest --test-dir build-native --output-on-failure
python3 scripts/smoke.py ./build-native/cachex-server
cd frontend
npm ci
npm run test:simulation
npm run build
npx playwright install --with-deps chromium
npm test
```

To exercise a running Compose instance, run `CACHEX_TEST_URL=http://127.0.0.1:6380/ npm test -- tests/native.spec.js` from `frontend/`. This browser test creates, reads and deletes a uniquely named key through the dashboard and verifies its value through the native HTTP API.

The smoke test starts an isolated server on an OS-assigned loopback port. For sanitizers configure separate build directories using `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"` or `-DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer"`, then build and run CTest. The browser suite captures real desktop and mobile images when Chromium is available.

## Engineering limits

- A single engine lock serializes command execution. Each connected session occupies a worker. Synchronous disk I/O and checkpoint construction hold the engine lock.
- Memory limits apply to estimated resident values. Staged writes, network buffers and container overhead contribute to actual RSS.
- LFU scans candidates, SCAN sorts the current keyspace, and collection updates copy the collection before admission. SCAN can skip or repeat keys across concurrent modifications.
- The journal retains historical frames after checkpointing. Recovery handles an incomplete final frame and assumes an intact snapshot and local filesystem with working sync and rename semantics.
- The wire protocol covers RESP arrays of bulk strings and the listed commands. There is no Redis authentication, replication, scripting, inline protocol or full Redis command compatibility.

## Independent study

[Prerequisites](docs/PREREQUISITES.md) · [Architecture and complexity](docs/ARCHITECTURE.md) · [File-by-file walkthrough](docs/CODE_WALKTHROUGH.md) · [Design decisions](docs/DESIGN_DECISIONS.md) · [Seven-day learning plan and résumé bullets](docs/LEARNING_PATH.md) · [Rebuild exercises](docs/REBUILD_GUIDE.md) · [50 interview questions](docs/INTERVIEW_QA.md) · [Delivery roadmap](docs/ROADMAP.md)
