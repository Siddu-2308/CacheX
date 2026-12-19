# Architecture

A native instance has one database and many sessions. A key maps to one tagged C++ value. Clients send commands as arrays of strings. The parser produces the same argument vector that the embedded CLI uses.

```mermaid
flowchart LR
    TCP[RESP client] --> L[POSIX listener]
    UI[React local console] --> L
    L --> Q[Bounded socket queue]
    Q --> W[Worker pool]
    W --> R[RESP session]
    W --> H[Beast HTTP adapter]
    H --> E[Engine]
    R --> E
    CLI[Embedded CLI] --> Local[Separate in-memory engine]
    E --> J[Append and fsync journal]
    E --> D[Dictionary and policy indexes]
    D --> S[Atomic checkpoint rename]
    Pages[GitHub Pages] --> Sim[TypeScript simulator]
```

## Trace a write

1. The listener accepts a descriptor, installs receive and send timeouts, and enqueues it. A condition variable wakes a worker. The queue holds at most 64 waiting sockets.
2. In RESP a request starts with an array length. A bulk field gives its byte count before its contents. The reader can retain bytes belonging to the next request. The socket boundary has no relationship to the command boundary.
3. The session either queues the arguments or calls the engine. An exclusive lock covers expiration, write-ahead logging, execution, indexes and counters. A GET can move a recency node and increment a frequency counter.
4. A durable operation gets a wall-clock timestamp and a complete journal frame. The server calls fsync before applying the command. A failed journal append terminates the process so later replies cannot acknowledge a broken history.
5. The engine prepares replacement values and checks the entire proposed write set against capacity. Protected destination keys cannot become victims. A successful update adjusts estimated bytes and the recency list before releasing the lock.
6. The adapter serializes the typed reply. RESP integers, bulk strings, errors, status replies, nil and arrays have distinct encodings. HTTP uses JSON.

## Data structures and costs

Let N be resident keys, M collection members, H scheduled deadline records, B total bytes processed and V victims. Times below exclude mutex waits, I/O and allocation stalls.

| Operation | Native representation | Time and additional space |
|---|---|---|
| GET, EXISTS, TYPE | Hash dictionary | Expected O(1) lookup plus hashing/copying bytes. GET copies its reply. Worst-case hash collisions cost O(N). |
| LRU touch, FIFO insertion | Two linked lists; entry stores both iterators | O(1) splice or append, O(N) total index space. |
| LRU/FIFO victim selection | Reverse policy list | O(1) for an unprotected tail; multi-key writes can skip protected destinations. |
| LFU eviction | Entry counter, recency tie-break | O(N) per victim; counters occupy O(N) space. |
| HGET | Unordered field map | Expected O(1) plus key and response bytes. |
| HSET, LPUSH, RPUSH, SADD, ZADD | Copy the collection, modify, weigh and commit | O(M+B) copying and weighing; ordered insertion adds O(log M) per member. Peak transient copy uses O(M+B) space. |
| ZRANGE | Ordered (score,member) tree and member-to-score map | O(M+B) worst-case scan. Updating a score removes the old pair. |
| EXPIRE | Min-heap of (deadline,key) | O(log H) scheduling. Each due record costs O(log H); rebuild when stale entries exceed a threshold. |
| KEYS / SCAN | Temporary key views | KEYS filters then sorts matches in O(N log N) comparisons at worst. SCAN partitions and partially sorts a page in O(N) average comparisons for 32 keys. Each uses O(N) views plus reply bytes. |
| Snapshot | Full serialization under exclusive lock | O(dataset bytes) time and transient storage, plus sync latency. |
| EXEC | Session queue, engine lock | Sum of member costs; one journal sync per batch. |

Memory limits govern the estimator. It charges for key and value payloads plus fixed record allowances. Bucket arrays, allocator fragmentation, temporary copies, clients and journal buffers can make RSS higher. Eviction never makes an individually oversized write fit.

## Deadlines

SET and MSET replace the value and clear its deadline. Numeric and collection updates retain an existing deadline. Renewing a key pushes a new record. When the old record reaches the top, the engine compares its timestamp with the entry's current deadline before deletion. PERSIST clears the entry timestamp. A command sweeps before execution; the listener also sweeps during its poll loop. TTL reports -2 for a missing key, -1 for a persistent key, otherwise remaining whole seconds rounded up.

## Transactions

MULTI starts a queue scoped to a TCP connection or CLI session. EXEC takes one lock, sweeps once and runs the queued commands in order with one logical timestamp. A command error becomes one array element; successful commands on either side keep their effects. DISCARD and disconnect drop pending operations. Syntax/type errors in ordinary queued commands are detected at execution. Nested MULTI fails. There is no WATCH, rollback or optimistic isolation protocol. The HTTP terminal stages a batch in its tab and posts one request on EXEC.

## Recovery contract

On a local filesystem honoring fsync and atomic rename, acknowledged durable commands are replayable after process failure. A fully recorded operation can survive a lost connection even if the client never received its reply. Retrying INCR after such a failure can double count. The journal records reads as well as writes because accesses change eviction order. INFO polls bypass the journal. Replay uses recorded wall times, preserving expiration decisions and victim selection. The first live command or sweep removes keys that expired during downtime.

The checkpoint records typed values, absolute deadlines, frequencies, arrival and recency order, policy, limit and journal offset. A temporary file is synced, renamed and its directory synced. Recovery starts from that offset, discards a short final frame and takes an advisory exclusive file lock. The log continues growing after a checkpoint. Keep the snapshot and journal together. The format targets the same implementation and clock representation. Media corruption, arbitrary byte edits, clock discontinuities, torn full-length frames and distributed failover are outside the tested guarantees.
