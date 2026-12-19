# 50 questions about CacheX

## Values and indexes

1. **What makes CacheX a database engine?** It owns the dictionary, typed values, deadlines and memory policies. Its command dispatcher defines validation, mutation and visibility. The network and HTTP layers translate requests into engine operations.
2. **What distinguishes nil from an empty string?** Reply carries an explicit kind. An empty bulk string has length zero; a missing GET is a nil bulk reply. A client can therefore cache an intentionally empty value.
3. **Why use a variant for values?** The tag identifies which representation is active, and C++ runs the correct destructor on replacement. Attempting a mismatched operation yields a typed command error. SET can replace any previous type.
4. **Is GET always constant time?** Hash lookup is expected constant time in entry count. Hashing a long key and copying a long reply both cost time proportional to bytes. Contention, expiration and durable journal sync can dominate either cost.
5. **Why keep two sorted-set indexes?** The member index locates a previous score during ZADD. The ordered tree emits members by score and then name. Updating a score must update both representations together or an old ranking can remain visible.
6. **How does LRANGE handle -1?** Negative indexes are shifted by the collection length; the end is inclusive. A three-element list queried with 0 -1 returns all three. Out-of-range positions simply contribute no items.
7. **Why stage collection writes?** The admission calculation needs the size of the proposed result before it can evict anything. Staging also leaves the old collection intact on validation or budget failure. Copying large collections increases latency and transient memory.
8. **What happens on INCR overflow?** The string must parse completely as a signed integer. The engine checks the relevant integer boundary before addition. Failure leaves the previous value and its deadline intact.
9. **How do MSET duplicate destinations behave?** The staging map keeps the final value for each destination. Capacity is checked against these distinct final values. A repeated destination is charged once.
10. **What consistency does SCAN provide?** It selects up to 32 currently visible keys in sorted order from a numeric offset. A stable dictionary yields deterministic pages. Insertion or deletion between calls can shift offsets, causing duplicates or omissions.

## Eviction and time

11. **How does an LRU hit change state?** The entry holds an iterator into the recency list. A splice moves the existing node to the front without a list search. The least recently accessed candidate is at the other end.
12. **Why keep arrival order separately?** FIFO depends on first insertion. Updating or reading an existing key changes recency while its arrival position stays fixed. Removing and later reinserting creates a fresh arrival.
13. **How is LFU decided?** Each entry maintains a frequency count. Eviction scans candidates from least recent to most recent and selects the smallest count. Keeping the first minimum supplies the recency tie-break.
14. **Can a frequently accessed key become too sticky?** Yes. Counts accumulate for its lifetime, so a formerly popular key can survive long after its workload changes. Periodic aging or approximate decaying counters would change that tradeoff.
15. **Can eviction break an MSET halfway through?** The engine calculates all replacements and the minimum required footprint first. It rejects an impossible write before selecting victims and excludes destination keys while evicting. Other clients see the command under one lock.
16. **Why does the process use more RAM than INFO reports?** INFO uses an estimator based on payloads and fixed allowances. Allocator metadata, bucket slack, temporary copies and network buffers consume additional memory. An operating-system memory cap needs headroom.
17. **What problem does the deadline heap solve?** Its minimum identifies the next possible expiration. A sweep examines due records instead of scanning every live key. Inserting a deadline and removing the minimum generally cost logarithmic time.
18. **Can an old timer delete a renewed key?** Each heap record carries the absolute deadline it was created for. The sweep compares it with the current entry deadline. A mismatch means the record was superseded.
19. **Why use both lazy and active expiration?** Command-boundary cleanup prevents clients from observing expired values. Background sweeps reclaim idle keys when clients stop sending requests. Both paths use the same cleanup routine under the database lock.
20. **Which clock should measure latency?** A monotonic clock measures elapsed time across a call. Persistence needs absolute wall time so deadlines survive restart. A wall-clock correction can affect expiration, which is one reason to document the clock choice.

## Networking and concurrency

21. **Can one recv call parse one command?** TCP provides a byte stream. One read may contain half a header, several commands or a partial value. The reader accumulates bytes and advances only when a field is complete.
22. **How are embedded newlines represented?** A RESP bulk string includes its byte length. The parser consumes that many bytes before checking its trailing CRLF. Bytes inside the payload do not terminate the argument.
23. **Why validate sizes before reading payloads?** A declared size drives buffering. The parser bounds the count, each bulk length and total payload before waiting for the body. Malformed frames receive an error and the session ends.
24. **Why does the worker queue have a limit?** Unbounded accepted sockets consume descriptors and memory while waiting for a worker. A bounded queue sheds excess arrivals. Idle sessions can still occupy the fixed worker pool until timeout.
25. **Why wait on a predicate?** Condition variables may wake spuriously, and another worker may consume the job first. Checking done or nonempty under the same mutex prevents a worker from popping an empty queue.
26. **Why protect GET with an exclusive lock?** GET updates access order, frequency and hit counters, and a command may first remove expired entries. Treating it as read-only would race with eviction. A separate shared lock suffices for copying the activity log.
27. **How is INCR made atomic?** Parsing the old value, checking its range and storing its successor all occur under one engine lock. The contention test checks the exact final count. Splitting read and write into separate client requests would lose this guarantee.
28. **What happens to an abandoned transaction?** Its queue belongs to a session object, not the global database. Destroying that object on disconnect releases queued arguments. No queued mutations reach the engine before EXEC.
29. **How does shutdown release active workers?** A signal stops the accept loop. The server marks the queue done, closes waiting sockets, shuts down active sockets and wakes sleepers. Joining worker threads keeps shared state alive until their final access.
30. **Why is an atomic client counter insufficient for the database itself?** One insertion changes several related structures, including the dictionary, byte total and policy lists. Independent atomic increments cannot make this entire transition consistent. A lock protects the cross-structure invariant.

## Persistence and transactions

31. **Where is the write-ahead point?** The engine appends the length-prefixed command frame and syncs the journal before applying the command. A crash after sync can leave a committed operation whose caller never saw a reply. Replay completes that operation.
32. **Why journal accesses that only read values?** Reads influence LRU and LFU ordering. Without recording them, a later insertion could evict a different key during recovery. Recording access history simplifies deterministic replay at a high disk cost.
33. **What happens to a torn tail?** Recovery replays complete frames from the checkpoint offset. If the last frame lacks all its declared bytes, the file is truncated to the last complete boundary. This does not detect arbitrary full-length corruption.
34. **How is an EXEC batch represented on disk?** One frame contains the batch timestamp and all member argument vectors. Replay either sees the whole frame or drops an incomplete tail. The durability boundary therefore matches batch visibility.
35. **What does a snapshot need beyond values?** Absolute deadlines, frequency counts, recency order, insertion order and the journal offset affect future behavior. Omitting any of these can change expiration or the next eviction after restart.
36. **Why rename a temporary checkpoint?** Writing directly over the current image could leave a partially replaced file. CacheX syncs the temporary image, renames it in the same directory and syncs the directory. A reader sees a published checkpoint boundary.
37. **Why lock the database directory's journal?** Two servers writing the same logical history can interleave incompatible state transitions. An advisory exclusive file lock prevents a cooperating second instance from starting against that journal.
38. **Does atomic execution imply rollback?** EXEC prevents other sessions from interleaving commands in the batch. A wrong-type error becomes an element in the result array. Successful earlier and later commands still take effect.
39. **What survives an unacknowledged request?** A synced complete frame can survive even if the process dies while sending its reply. Blindly retrying INCR could increment twice. Exactly-once client behavior would need request identifiers and durable deduplication.
40. **Why retain configuration during recovery?** Changing the memory budget or policy changes eviction decisions during replay. The snapshot records both and the loader rejects mismatches. Migrating policy would need an explicit controlled transition.

## Verification and operations

41. **What exactly does the benchmark measure?** It measures native in-process command execution on a prefilled keyspace, including locking and reply creation. There are no sockets or durable syncs in the timed loop. Its throughput cannot be quoted as durable TCP throughput.
42. **Why can four callers be slower than one?** The engine serializes mutations and access metadata updates. Contenders add scheduling and cache-coherence overhead. Throughput depends on critical-section length and contention as well as core count.
43. **How is p99 calculated?** Collect per-operation elapsed times, sort them and select the nearest-rank 99th percentile. This exposes slow operations hidden by the mean. It describes the measured sample and workload only.
44. **What does the crash test establish?** A child checkpoints a sorted set, commits a transaction and exits without normal destructors. The parent appends an incomplete tail, reopens the directory and verifies recovered values. Power-loss behavior depends additionally on filesystem and hardware sync semantics.
45. **What can TSan miss?** It observes data races on executed code paths. A logically incorrect ordering protected by locks can pass it, as can an untested path. Assert application invariants such as the exact final counter alongside sanitizer runs.
46. **How do you verify disconnect cleanup?** The session test repeatedly opens socket pairs, fragments commands, sends malformed requests and releases descriptors. RAII closes owned handles. Leak detection and tracking descriptor counts help catch different resource leaks.
47. **How does the dashboard know which engine it controls?** A build-time native mode or explicit native query selects HTTP. The static Pages build defaults to the TypeScript store and labels it as a browser demo. Both routes use command arrays.
48. **Why does browser concurrency need its own label?** Simulated clients interleave work on a JavaScript event loop. Native HTTP clients also incur transport and server work. Browser timings include timer quantization and cannot establish native threading performance.
49. **How are administrative snapshots restricted?** The HTTP adapter requires its local-console host and custom request header. Snapshot creation additionally requires a loopback peer or a matching configured admin token. A Docker bridge may therefore require a token even through the host's loopback port.
50. **Which improvement would you measure first?** For a durable workload, measure fsync latency and throughput with the current one-frame-per-operation policy. Compare a group-commit prototype under the same workload, recovery tests and acknowledgement contract. Report tail latency as well as total operations.
