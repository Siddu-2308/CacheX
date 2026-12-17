# Delivery sequence
| Phase | Deliverable | Gate |
|---|---|---|
| 1 | String dictionary, typed replies, CLI | Compile and exercise command validation |
| 2 | Collections, TTL heap, eviction indexes | Check ordering, deadlines and capacity |
| 3 | RESP framing and bounded TCP workers | Check partial frames, sessions and concurrency |
| 4 | Durable mutations, checkpoints and session transactions | Recover a transaction and interrupted tail |
| 5 | HTTP adapter and six dashboard views | Build native and browser clients |
| 6 | Policy experiments and measured workloads | Exercise changes of state and percentile reporting |
| 7 | Containers, CI and static Pages build | Verify build inputs and deployment paths |
| 8 | Regression suite, screenshots and study guides | Run available gates and record limitations |

## Verification record

The baseline CLI passed its phase-one build and test. Subsequent gates added typed values and eviction, a network server, transaction and recovery tests, the HTTP and React consoles, workload experiments and packaging. The final four native CTest targets passed in the ordinary build, the ASan/UBSan build with leak detection disabled, and the TSan build. LeakSanitizer could not initialize in the restricted environment. The protocol integration test checks the process descriptor count after 100 sessions and HTTP requests.

Browser simulation assertions passed on the transpiled TypeScript. The offline Vite build completed and supplies the standalone demo. The production Recharts build, Chromium desktop and mobile walkthrough, and real TCP and HTTP smoke tests passed locally. Container startup and Pages deployment require separate verification.
