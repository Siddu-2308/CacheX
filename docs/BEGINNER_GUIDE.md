# Learn CacheX by tracing one key

Start with a counter. By the end you should be able to explain why two clients can safely increment it, which reads change its eviction chances, and why retrying a lost response can increment it twice.

## 1. Run a small experiment

You need functions, loops, strings, references, classes and vectors. Review [prerequisites](PREREQUISITES.md) for tool installation and self-checks. Learn the operating system topics when you reach the server.

From the repository root, build with debug symbols. The CLI owns a temporary database that disappears on exit.

```sh
cmake -S . -B build-learn -DCMAKE_BUILD_TYPE=Debug
cmake --build build-learn --parallel 2
ctest --test-dir build-learn --output-on-failure
./build-learn/cachex-cli
```

Enter each line separately. Predict the result before pressing Enter.

| Input | Reply | Why |
|---|---|---|
| `GET visits` | `$-1` | The key is absent. |
| `SET visits 4` | `+OK` | The engine stores a string. |
| `MULTI` | `+OK` | This session opens a queue. |
| `INCR visits` | `+QUEUED` | The stored string is still 4. |
| `GET visits` | `+QUEUED` | Reads can be queued too. |
| `EXEC` | An array with integer 5 and bulk string "5" | The first command changes the value that the second reads. |
| `GET visits` | `$1` followed by `5` | The prefix counts payload bytes. |

Press Ctrl+D to leave. To debug the same experiment, run `gdb ./build-learn/cachex-cli`, set `break cachex::Engine::commit`, then `run`. Enter the SET. Try `print writes`, `print used`, `next`, and `finish`. Draw the map before and after the call.

## 2. Choose the right entry point

```mermaid
flowchart LR
  CLI[Embedded CLI] --> Local[Private Engine]
  TCP[RESP client] --> Pool[Listener and worker pool]
  UI[React in native mode] --> Pool
  Pool --> Parser[RESP Reader]
  Parser --> Session[CommandSession]
  Session --> DB[Shared Engine]
  Pool --> HTTP[HTTP adapter]
  HTTP --> DB
  DB --> Files[Journal and snapshots]
  Browser[Static React demo] --> Store[TypeScript Store in this tab]
```

The two C++ engines use the same class in separate processes. A key set in the embedded CLI will be missing from a fresh server. Use a RESP client connected to the server when demonstrating shared state.

## 3. Follow the code in this order

### First pass — command to reply

1. [Unit examples](../tests/unit/engine.cpp) show inputs and assertions. Start at `main`. A failed `CHECK` prints its line and exits even in release builds.
2. [CLI main](../src/cli/main.cpp) reads one line. `std::quoted` lets "Travel mug" occupy one argument. An `Args` is a vector of strings. Moving it hands its storage to the next layer.
3. [Session header](../include/cachex/session.hpp) and [implementation](../src/commands/session.cpp) keep pending commands private to a connection. `execute` recognizes transaction verbs, checks limits, queues work or calls the engine. `resetTransaction` clears the commands, byte estimate and open flag together.
4. [Engine header](../include/cachex/engine.hpp) defines the data model. `commandName` normalizes the verb alone, preserving key case. `number` uses `from_chars` and checks that every character was consumed. `Reply::str/ok/err/num/list` construct typed replies. A default reply is nil. `Value` uses `std::variant`, a box containing exactly one supported type. `std::get<List>` checks its tag. The variant order also defines snapshot type numbers.
5. Read [engine.cpp](../src/engine/engine.cpp) by function name using the next table. First ignore persistence and pretend the memory limit is huge.

```mermaid
sequenceDiagram
  participant S as Session
  participant E as Engine
  participant J as Journal
  participant M as Map and indexes
  S->>E: execute SET visits 4
  E->>E: process locks and expires due keys
  opt Persistence enabled
    E->>J: append frame and fsync
  end
  E->>E: run then valueCommand stages writes
  E->>M: commit checks capacity and updates indexes
  E-->>S: status OK after unlocking
```

| Function | What to follow |
|---|---|
| Constructor and destructor | Validate policy and restore if given a directory. The destructor in journal.cpp closes the log descriptor. |
| execute, batch, process | Wrap one command or pass a vector. Take one lock and timestamp, expire keys, record activity, journal when enabled and run in order. A single uppercase INFO bypasses counters and journaling. |
| recordActivity, activity | Keep up to 100 timestamped verb names. A shared lock protects copying the newest first. This dashboard history cannot rebuild values. |
| run | Check command shape, dispatch and turn bad integer or variant access into an error reply. PING and INFO need no key. |
| valueCommand | GET updates counters and touches the entry. INCR and DECR check signed overflow before arithmetic. SET and MSET stage replacements in a sorted map. The last assignment to a repeated key wins. |
| collectionCommand | Copy a collection before mutation. Lists use a deque, hashes map fields to strings, sets deduplicate, and Ranked stores both member → score and ordered (score, member) pairs. Updating a score removes its old pair. |
| multiKey | EXISTS counts repeated hits. DEL removes on the first hit. MGET preserves positions with nil for missing or non-string keys. |
| range | Convert negative endpoints using length and clamp to bounds. For [a,b,c], -2 through 99 becomes 1 through 2. The deque jumps to b. The score tree walks from the beginning. |
| listKeys | KEYS filters with fnmatch and sorts. SCAN partitions at the offset and partially sorts up to 32 results. Borrowed string views live only while the keys remain stable. A concurrent insertion between pages can shift offsets. |
| Reply::resp | Encode status, integer, bulk string, nil, error or array. For arrays, recursively encode each child. |

### Second pass — memory and time

An unordered map hashes a key to a bucket and checks equality. Lookup is expected O(1) in the number of keys, plus hashing and copying bytes. Collisions can make it O(N). A doubly linked list can move a known node in O(1) but finding it by name would cost O(N). Each Entry holds iterators to both list nodes, so `touch` can use `splice` directly and increment frequency. `remove` erases both nodes, adjusts bytes and erases the map entry last.

**Dry run with a 196-byte budget.** Each one-letter key and one-byte string costs 96 + 1 + 1 estimated bytes. The front of each list is newest.

| Step | Recency | Arrival | Frequency |
|---|---|---|---|
| SET A 1 | A | A | A=1 |
| SET B 1 | B A | B A | A=1, B=1 |
| GET A | A B | B A | A=2, B=1 |
| SET C 1 | Needs 98 bytes | Needs one victim | Decide before inserting |

Read `estimatedEntryBytes`, `commit`, then `chooseVictim`. The estimator examines the active type and counts each stored payload. The admission check subtracts the old sizes of destinations before checking the proposed values. An impossible request fails before eviction. Otherwise LRU drops B, FIFO drops A, LFU drops B, and noeviction rejects C. LFU walks oldest first and keeps the first equal minimum. A protected destination is skipped, even at the tail.

**Clock exercise.** At second 0 run EXPIRE A 5. At second 2 renew for 10 seconds. The min-heap now holds (5,A) and (12,A). At second 5, `expire` pops the first pair and sees the entry says 12, so A survives. At second 12 the times agree and A is removed. `updateDeadline` handles TTL, EXPIRE and PERSIST. TTL reports -2 for missing and -1 for persistent. SET clears the timer while INCR preserves it. `sweep` also checks during idle listener iterations. Rebuilding an oversized heap bounds stale records.

| Native operation | Time | Additional storage |
|---|---|---|
| LRU/FIFO single eligible tail | O(1) expected | Two list nodes per key overall |
| LFU with one destination | O(N) per victim | One counter per key |
| Push or pop one of H deadlines | O(log H) | O(H) records overall |
| SCAN page | O(N) average for fixed page size | O(N) views plus reply |
| Collection update of M members | O(M) copy and weighing plus insertion costs | O(M) copied elements |
| LRANGE returning R items | O(R) plus returned bytes | Reply storage |

These estimates exclude I/O, lock waits and variable string costs. For W staged destinations, checking protection in the ordered write map costs O(log(W+1)) per candidate. See [architecture](ARCHITECTURE.md) for more.

### Third pass — sockets and concurrency

- [Server interface](../include/cachex/server.hpp) defines FileDescriptor. Its destructor closes an owned socket at scope exit, including during exceptions. This pattern is called RAII. The atomic client counter tracks individual increments across threads.
- [Listener](../src/networking/main.cpp) uses `env` for defaults, `setting` for bounds and `stop` for the signal flag. In `main`, socket creates an endpoint, bind assigns an address, listen enables connections, poll waits and accept returns a new descriptor. `handleConnections` waits on a condition variable with a predicate. It removes one job under the queue mutex, releases that mutex during I/O and closes the connection after serving. Shutdown wakes blocked sockets before the jthreads join.
- [Socket session](../src/networking/session.cpp) uses `serve` to dispatch from the first byte. `Reader::fill` appends chunks. `line` finds CRLF, `bulk` takes an exact byte count and `command` validates and assembles arguments. `writeResponse` loops because one write can send only a prefix.

Trace `*2\r\n$3\r\nGET\r\n$1\r\nA\r\n`. The array contains two fields of lengths three and one. Split the input after GE. The reader waits for T and the terminator. Extra bytes remain buffered for the next command.

**Why lock GET?** It can update recency, frequency and hit counters. The engine mutex also keeps read/add/write together for INCR. Without it, two threads could both read 4 and both write 5. With it, the second reads 5 and writes 6. EXEC holds the lock across the batch. If INCR fails on text, a following SET still runs. Atomic visibility here gives isolation from interleaving, without rollback.

### Fourth pass — recovery

Read [journal.cpp](../src/persistence/journal.cpp) in pairs.

| Writer | Reader | Contract |
|---|---|---|
| writeNumber, writeString | Decoder::readNumber, readString | Eight little-endian bytes encode a number or string length. Bounds checks precede consumption. A string can contain a zero byte. |
| writeAll, syncFile, journal | replayJournal | Retry interrupted writes, sync one length-prefixed frame per batch and replay complete frames at recorded times. Reads can affect future eviction. |
| snapshot, checkpoint | restore, loadSnapshot | Lock the engine, serialize values and policy metadata, sync a temporary file, rename it and sync the directory. Startup locks the journal, checks configuration, rebuilds indexes and resumes at the saved offset. |

**Crash exercise.** Checkpoint visits=4 at offset 100. Suppose a complete INCR frame ends at 160 and a subsequent frame has only three header bytes. Recovery loads 4, seeks to 100, applies INCR once, and truncates the incomplete tail at 160. The answer is 5. A crash after sync but before the reply can leave a durable increment the client never saw. Blind retry can yield 6. The journal retains old frames, and torn-tail handling assumes an intact checkpoint.

### Fifth pass — from a button to the engine

In the native console, open the browser Network panel and run GET visits. Look for a POST to /api/command with body `["GET","visits"]` and header `X-CacheX: console`. A missing key becomes JSON null. In demo mode the same action reads a JavaScript map.

[HTTP adapter](../src/api/http.cpp) starts in `httpSession`. Beast parses bounded request bodies. `handleCommand` checks the host and custom header, parses JSON and calls execute or batch. `canSnapshot` additionally checks the peer or admin token. `jsonReply` converts nested replies, `fail` builds errors and `serveAsset` validates paths before opening files. GET /api/status combines INFO, client count and activity. Ordinary database access assumes trusted local clients.

Read these files under [frontend/src](../frontend/src) in order.

| File | Functions and exercise |
|---|---|
| client.ts | command selects the simulator or post. post sends JSON and checks errors. status refreshes telemetry. terminalCommand keeps a pending array across separate HTTP requests and sends one batch on EXEC. |
| store.ts | words parses quoted input, integer checks safe numbers and seeded builds the sample store. sweep scans deadlines. size and used estimate bytes. evictionCandidates orders eligible victims and write checks capacity first. transaction manages queued commands. scan and matchKeys list keys. execute dispatches using local valid, read, entry and put helpers. Compare the simulator's full sort with native SCAN. |
| main.tsx | slug and current map hash routes to pages. App stores state. poll samples status, keeps 40 latency points and estimates operations per second from counter differences. The effect cleanup stops the interval. |
| Explorer.tsx | Explorer calls load to walk cursors and fetch types and TTLs. inspect chooses the matching read command. saveChanges confirms edits, submits a typed command and reloads. Delete sends DEL. |
| Terminal.tsx | Terminal submits parsed arguments and records result and elapsed time. Arrow keys navigate history and Tab completes command names. |
| Visualizer.tsx | Visualizer owns an isolated store. act saves the previous key order, executes one command and requests a render. Try the A/B eviction exercise. |
| Lab.tsx | Lab.run starts a workload. Each runClient claims an index before awaiting its operation. Sorted samples yield nearest-rank percentiles. Native runs write live bench keys and can evict data. Use a disposable instance. |
| Management.tsx | Management saves and restores browser rows with localStorage. Native mode requests SNAPSHOT. A browser checkpoint and a native database are separate. |
| LatencyChart.tsx, OfflineChart.tsx | LatencyChart renders Recharts. The offline LineChart maps samples to SVG coordinates and draws a path. |
| Panel.tsx, format.ts, style.css | Panel wraps children in a common layout. fmt, latency and display format numbers, milliseconds and typed results. CSS media queries adapt the layout for mobile. |

### Sixth pass — verify each claim

| Files | What to reproduce |
|---|---|
| tests/unit/engine.cpp | checkEstimatedBytes verifies the resident estimate for every type. checkScanPages covers 32+32+1 keys. checkRangeBoundaries compares list and score order. checkMultiKeyCommands distinguishes missing, empty and repeated keys. main exercises types and policies. |
| tests/unit/deadlines.cpp | main renews and clears timers, discards a queue, runs a mixed-success batch and rejects an oversized MSET. |
| tests/integration/recovery.cpp | main forks a child, checkpoints all types, simulates abrupt exit and appends a torn tail. Eight threads then increment a shared counter 1,000 times each. |
| tests/integration/session.cpp | main fragments RESP over socket pairs. descriptors checks leaks and http sends raw command, batch and forbidden requests. |
| tests/benchmarks/engine.cpp | main preloads keys, releases workers through a barrier, joins them and sorts timings. Compare one and four callers using [benchmark notes](BENCHMARKS.md). |
| scripts/smoke.py | Start a temporary loopback server, discover its port and exercise RESP and HTTP before shutdown. |
| frontend/tests/simulation.mjs | Transform store.ts and test commands, policies, scan pages, globs and a controlled clock. |
| frontend/tests/console.spec.js, native.spec.js | Playwright drives the built demo on desktop and mobile. The native test creates a unique key, checks it via HTTP, reloads and deletes it. |
| CMakeLists.txt, Dockerfile, compose.yaml | CMake links the engine and session libraries into programs and tests. Docker builds the console and native targets in separate stages. Compose publishes loopback and persists /data. |
| .env.example, .gitignore, .dockerignore | Compare configurable defaults with files excluded from Git and Docker build contexts. Keep secrets local. |
| frontend/index.html, package.json, package-lock.json, vite.config.js | HTML provides the mount point. npm scripts drive builds and tests. The lockfile pins dependencies. Vite selects a chart implementation and proxies development API calls. |
| scripts/standalone.py | inline_script and inline_style embed built assets into docs/cachex-demo.html and the script appends dependency licenses. Edit source components before regenerating the bundle. |
| .github/workflows/checks.yml, pages.yml | Verify runs native, sanitizer and container checks. Browser console builds and tests the static site and restricts deployment to main. |

See the [README](../README.md) for commands, [demo](DEMO.md) for a UI tour, [design decisions](DESIGN_DECISIONS.md) for tradeoffs and [roadmap](ROADMAP.md) for project history. The banner and screenshots illustrate the UI. LICENSE contains the distribution terms.

## Rebuild it without looking

Close the implementation and write a failing test before each step. Compare your solution only after the test passes.

1. Implement SET and GET with a map. Prove that an empty string and an absent key give different replies.
2. Add a list and a map of iterators. Fit exactly two keys and reproduce the eviction table. Add FIFO, LFU and rejected writes.
3. Add an injectable clock and heap. Pass the second-5 and second-12 renewal checks without sleeping.
4. Build a parser that accepts the example GET one byte at a time and twice in one buffer. Reject a negative bulk length.
5. Add a queue per client and one engine lock. Verify DISCARD, mixed EXEC replies and exactly 8,000 increments.
6. Write one frame per batch. Cut a disposable journal at every byte of its last frame and recover only complete batches.
7. Build a page with a text input and JSON output. Show the Network request and explain where MULTI state lives.

## Interview rehearsal

**Why use two ordered indexes for a sorted set?** A member lookup finds the old score. The second index orders by score and then name. Without the first, changing a score could require searching the entire order.

**Can a failed MSET evict some keys?** Capacity rejection happens before choosing victims. The staging map contains the final distinct destinations and their proposed values.

**Does a page of 32 make SCAN constant time?** The output is bounded. Each native call still gathers all keys and partitions them. Multiple calls can see different key sets.

**Why might four workers be slower than one?** They can overlap socket waits, but command execution and durable sync share one engine lock. Contention adds overhead.

**How would you describe your contribution?** Explain how you used Codex, then demonstrate a decision you can defend. For example, implement the renewal check from memory and show the failure when you omit it.

Continue with [50 interview questions](INTERVIEW_QA.md), [rebuild exercises](REBUILD_GUIDE.md) and the [seven-day plan](LEARNING_PATH.md).
