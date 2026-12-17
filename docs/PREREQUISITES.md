# Prerequisites

| Topic | What to understand | Quick check |
|---|---|---|
| C++ lifetimes | An object owns resources until destruction. A reference or iterator can outlive its referent. | Explain why removing a list node invalidates its stored iterator. |
| Standard containers | Hash lookup, tree ordering, deque ends, priority queues and their iterator guarantees. | Insert equal scores into a set of (score,name) pairs and predict iteration order. |
| Operating systems | File descriptors, blocking calls, threads, process exit and page cache. | Explain why a successful write alone cannot establish disk durability. |
| TCP | Reliable ordered bytes, partial reads, pipelining and EOF. | Draw two valid ways for one command to arrive in three reads. |
| Concurrency | Mutex ownership, a critical section, predicate waits and lock ordering. | Split increment into read/add/write and demonstrate a lost update. |
| Databases | Visibility, atomic execution, recovery and eviction. | Distinguish a lost reply from a lost write. |
| Web tools | React state, fetch, a build artifact and static hosting. | Explain where data lives when a Pages tab executes SET. |

On Ubuntu, install build-essential, cmake, libboost-dev, nlohmann-json3-dev and python3 for native development. Node 22.12 or newer builds the console. Playwright installs its own Chromium. Docker Compose provides the packaged path. No Redis server or external database is required.
