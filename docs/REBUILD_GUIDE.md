# Rebuild exercises

1. **Dictionary and replies.** Start with unordered_map<string,string>. Separate a missing key from an empty string. Test both wire encodings before introducing more types.
2. **Typed storage.** Replace the mapped string with a variant. Add HSET and reject GET on a hash. Treat a wrong-type response as an ordinary command error.
3. **Memory admission.** Give each entry a size estimate. Stage a two-key update that exceeds the limit on its second key. Verify the original values and cardinality survive.
4. **Recency and frequency.** Put each key in two lists and store list iterators in the entry. Change the LRU ordering without allocating a fresh node. Add LFU with recency tie-breaking.
5. **Expiration.** Push (time,key) records into a heap. Renew an existing deadline, then advance beyond the old timestamp and prove the key survives. Add a periodic sweep and measure stale heap growth.
6. **Wire parser.** Consume array headers, bulk lengths, payloads and CRLF from a byte buffer. Test payloads containing NUL and CRLF, invalid lengths and several commands in one chunk.
7. **Concurrency.** Feed accepted descriptors through a bounded queue. Make 8 threads increment the same counter 1,000 times; check the exact result repeatedly and run TSan.
8. **Transactions.** Queue commands per session. Take the database lock once for EXEC. Return one reply per operation, including errors; verify DISCARD and disconnect.
9. **Crash recovery.** Encode one transaction per length-prefixed frame. Replay at recorded time, checkpoint by atomic rename and reject a mismatched configuration. Test an incomplete frame after a valid commit.
10. **Observe and compare.** Build a terminal that uses JSON over HTTP. Run identical commands through native and browser adapters. Compare response shape, expiration and error behavior. Explain differences in integer range, timings and storage estimates.

## Stretch experiments

Replace the LFU scan with frequency buckets and quantify memory overhead. Add a scan index with stable continuation semantics. Prototype group commit and measure its effect on p99 latency. For each change retain the original workload and correctness tests so a speedup cannot hide changed semantics.
