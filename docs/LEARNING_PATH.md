# Seven-day independent learning plan

Start with the [beginner guide](BEGINNER_GUIDE.md) for a runnable example, function map and dry runs.

| Day | Read and trace | Deliverable to build yourself |
|---|---|---|
| 1 | Compile the CLI, trace SET/GET through a variant and typed Reply. | Implement DEL and distinguish missing, empty and wrong-type values. |
| 2 | Draw hash dictionary, arrival list and recency list after A,B,read A,C. | Reimplement LRU in isolation, then prove a failed oversized MSET leaves both keys untouched. |
| 3 | Follow EXPIRE, renewal, PERSIST and the stale record check. | Add a fake clock to a practice engine and test expiration without sleeping. |
| 4 | Read the RESP parser and worker queue. Split a frame after each possible byte. | Write a length-prefixed echo session, close halfway through a bulk value, and verify cleanup. |
| 5 | Examine journal barriers, replay timestamps and snapshot publication. | Interrupt a disposable copy after writing each prefix of a frame and verify the recovered prefix. |
| 6 | Queue a batch on two clients and reason about which histories are possible. | Implement the session queue independently, then benchmark one and four callers with a barrier. |
| 7 | Compare the native server, browser simulator and performance lab. | Give a five-minute architecture tour; reproduce a benchmark and explain its largest limitation. |

## Resume bullets

- Implemented a C++20 in-memory database with five value types, bounded memory admission, heap-scheduled expiration and three eviction algorithms.
- Built a POSIX TCP service with bounded worker queues, RESP framing, atomic session batches and restart recovery from a synchronized command journal and checkpoints.
- Developed a responsive React database console and browser simulator, with native regression tests for contention, torn journal tails, eviction and fragmented network requests.

Use these statements after you can demonstrate the behavior and explain the underlying code. Record your own hardware and workload before citing throughput in an interview.
