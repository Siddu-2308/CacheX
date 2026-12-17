# Native engine microbenchmark

One observed run on an Intel Core i7-13650HX, x86-64 Linux, 20 logical CPUs visible, GCC 15.2, C++20, -O3 -DNDEBUG and pthreads. Each process uses a fresh 64 MiB LRU engine with persistence disabled. The benchmark preloads 1,024 keys, then issues four GETs per SET using deterministic key selection and five-byte string values. All reads hit. Each caller completes 25,000 operations after a shared start barrier.

| Callers | Operations | Throughput (ops/s) | P50 µs | P95 µs | P99 µs |
|---:|---:|---:|---:|---:|---:|
| 1 | 25000 | 2955938 | 0.281 | 0.433 | 0.482 |
| 4 | 100000 | 1134655 | 1.659 | 9.823 | 15.727 |

The throughput timer spans barrier release through worker completion. Per-command timings start after argument construction and end after dispatch returns. Nearest-rank percentiles include mutex waits. Four callers contend for the same engine lock. There was no CPU pinning, sustained thermal control, repeated-trial interval, eviction pressure, network traffic or WAL sync in this measurement.

## Reproduce

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target cachex-bench --parallel
./build-release/cachex-bench 1
./build-release/cachex-bench 4
```

The columns emitted are caller count, operation count, operations per second, P50, P95 and P99 in microseconds. Run several trials on an idle host before comparing machines or changes. Record the compiler, CPU, governor, payload, capacity, persistence and client workload with your results.

## Dashboard lab

The native HTTP lab measures end-to-end elapsed time as seen by the browser, including fetch, worker scheduling, JSON and journal sync. The Pages lab uses an isolated JavaScript store and an event loop. It runs the same deterministic mix against each selected policy and shows measured throughput, latency percentiles and hit/miss counts. Browser timer resolution may round very short operations to zero. No native HTTP or TCP throughput figure was collected on the restricted development host.
