# Design decisions

| Decision | Practical consequence | Alternative and tradeoff |
|---|---|---|
| One lock per database | An EXEC batch has a clear linearization interval. All policy indexes stay consistent. | Sharding improves parallelism but requires ordered cross-shard locking and a global eviction strategy. |
| Bounded blocking worker pool | Simple ownership from accept through disconnect; idle clients occupy workers until timeout. | An epoll reactor can multiplex more idle sockets and needs a connection state machine. |
| Write-ahead command frames | One batch is one recoverable unit. Persisting access history makes eviction reproducible. | Logging only final value changes reduces read traffic but must encode victims and policy metadata separately. |
| Synchronous fsync | An acknowledgement follows durable append; disk latency dominates the durable path. | Group commit amortizes sync cost and requires coordinating acknowledgements across waiters. |
| Copy before admission | An oversized multi-key write leaves old values intact. A large collection update copies its contents. | In-place operations with explicit undo records reduce copying and increase failure-path complexity. |
| LFU scan | Simple deterministic least-frequency selection with LRU tie-breaking. | Frequency buckets can remove the scan at the cost of more mutable indexes. |
| Dual sorted-set indexes | A member has one current score and a tie-stable position by member name. | A skip list supports efficient ordered traversal; implementing rank spans would improve positional ranges. |
| Host-header and custom-header checks on HTTP writes | Localhost UI origin works without a permissive CORS policy. Native administrative snapshots also check the peer or secret. | Remote deployment would need identity, access control for every data operation, transport encryption and an independent security review. |
| Independent browser store | Static hosting can demonstrate eviction and transactions without a service account. | Compiling the C++ engine to WebAssembly would reduce semantic drift but requires a distinct clock, filesystem and threading integration. |

## Memory pressure example

With two equally sized entries A and B, insert A then B, read A, and insert C. LRU removes B. FIFO removes A. LFU removes B because A has the higher access count. Under noeviction the insert returns an error. In all four cases the admission check happens before any removal. The unit test uses a 196-byte budget and one-byte keys and values to make the decision deterministic.
