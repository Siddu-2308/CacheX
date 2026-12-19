# Code walkthrough

Start with the [beginner guide](BEGINNER_GUIDE.md) for a runnable example, function map and dry runs.

Start with the unit test and follow one command through the table below. The desktop console, HTTP adapter and RESP client ultimately share the same native command path.

| File | Responsibility and reading exercise |
|---|---|
| include/cachex/engine.hpp | Inspect Args, Reply, Value, Ranked and Entry. Identify which members own their storage and which store list iterators. |
| src/engine/engine.cpp | Follow execute → process → run. Find the admission check, removal loop and commit loop. Trace the effect of SET on bytes and deadline. Reply::resp recursively encodes arrays. |
| include/cachex/session.hpp, src/commands/session.cpp | CommandSession owns a pending batch. Follow MULTI, a wrong-type operation and EXEC. Identify why a queue belongs to a session. |
| src/cli/main.cpp | A line reader uses std::quoted to build arguments. Its engine is embedded in this process and starts empty. |
| include/cachex/server.hpp | FileDescriptor releases its socket in its destructor. The active-client gauge is atomic across workers. |
| src/networking/main.cpp | Follow socket → bind → listen → poll → accept. Examine the predicate around the condition variable and how pending and active descriptors are handled at shutdown. |
| src/networking/session.cpp | Reader::line locates CRLF; bulk consumes exactly the declared byte count. serve loops over pipelined requests and distinguishes HTTP by its initial byte. |
| src/api/http.cpp | Beast limits request bodies. jsonReply recursively maps result kinds. Static assets share the listener; browser commands require a custom header. |
| src/persistence/journal.cpp | writeNumber, writeString and Decoder implement little-endian framing. journal syncs one frame. checkpoint writes a temporary image. restore rebuilds the indexes and replays complete frames. |
| frontend/src/store.ts | Store provides typed browser values and an admission simulation. seeded creates the demo dataset. Compare browser accounting and integer validation with C++. |
| frontend/src/client.ts | Selects browser or HTTP transport, requests status and collects command history. terminalCommand manages stateless HTTP batching. |
| frontend/src/main.tsx | Hash navigation works on Pages without server rewrites. The overview samples status latency and computes a throughput delta. |
| frontend/src/Explorer.tsx | Browse SCAN pages, inspect type-specific values, confirm changes and refresh. |
| frontend/src/Terminal.tsx | Parse quoted arguments, navigate history, complete commands and display elapsed browser time. |
| frontend/src/Visualizer.tsx | A small independent Store makes each victim and access count visible. |
| frontend/src/Lab.tsx | Multiple asynchronous clients issue a deterministic mixed workload. Sorted timings supply nearest-rank percentiles. |
| frontend/src/Management.tsx | Reads active configuration and activity. A browser checkpoint uses localStorage. A native checkpoint invokes the gated endpoint. |
| frontend/src/LatencyChart.tsx, OfflineChart.tsx | Recharts renders the normal build. An explicitly selected SVG renderer supports dependency-limited verification. |
| frontend/src/Panel.tsx, format.ts, style.css | Shared section layout, number formatting, responsive navigation and theme. |
| tests/unit/engine.cpp, deadlines.cpp | Validate values, capacity, policy order, transaction errors and deadline replacement. |
| tests/integration/recovery.cpp, session.cpp | Abrupt process exit, repaired journal tail, shared-counter contention and real byte-stream framing over socket pairs. |
| tests/benchmarks/engine.cpp | Prefill the dictionary, synchronize callers, measure each operation and report sorted latency samples. |
| frontend/tests/console.spec.js | Playwright routes actual built assets into Chromium and exercises desktop and mobile flows. |
| scripts/smoke.py | Starts a native server and crosses real TCP and HTTP boundaries before graceful shutdown. |
| Dockerfile, compose.yaml, .github/workflows | Build and package, publish a loopback port, persist data, run sanitizer gates and deploy a tested static site. |

## Debugging trace

For SET a 1 followed by INCR a, stop in Engine::run twice. The first call builds a replacement string. The second looks up the entry, parses a signed integer with from_chars, checks overflow, and prepares the replacement. Inspect used before and after both operations. The second update splices the same recency iterator to the front. In a durable instance inspect the journal size before the operation returns. The CLI follows the same engine path with journaling disabled.
