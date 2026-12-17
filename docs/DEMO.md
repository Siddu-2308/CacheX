# Running the console

## Browser simulation

From frontend run npm ci, then npm run dev and open the URL Vite prints. A Pages build uses relative assets and hash routes. Reloading starts a fresh sample dataset. Server management can save and restore one explicitly requested checkpoint in localStorage. All data stays on the browser origin.

1. Open Key explorer, search for region, and inspect app:region.
2. In Command terminal run MULTI, SET counter 7, INCR counter and EXEC on separate lines. GET counter now returns 8. Arrow keys recall commands and Tab completes a verb.
3. In Algorithm visualizer read A and insert a key. Compare the victim with FIFO in a fresh arena. Set a five-second TTL and watch the entry disappear.
4. Run Performance lab with 500 operations, four simulated clients and 80% reads. Change the policy and repeat. Each simulated run starts empty. Timer resolution can yield zero-duration observations.
5. Inspect Server management for the active budget and operation log. The Overview chart measures elapsed status calls. An idle instance may legitimately show zero throughput or a flat chart.

## Native mode

Docker serves a native-mode frontend and engine from the same origin. A source build can embed native mode with VITE_CACHEX_MODE=native npm run build. Start the server from the repository root, then open http://127.0.0.1:6380/. In development, Vite proxies /api to that port; use /?native to select it. Native keyspace starts empty. Native lab runs create or replace bench:* keys and can cause eviction.

HTTP JSON command requests use POST /api/command and an array such as ["GET","counter"]. Send Content-Type: application/json and X-CacheX: console. Use localhost or 127.0.0.1 as the host. POST /api/batch takes an array of command arrays. GET /api/status returns the native INFO vector, client gauge and recent command names. Snapshot requires the loopback peer or the configured X-Admin-Token header. Keys and values should be UTF-8 for the HTTP UI; RESP is the binary interface.

## Simulation differences

The simulator estimates bytes using JSON, uses JavaScript safe integers and supports * and ? in glob patterns. Native integer scores use signed 64-bit values. Sorted order may differ for non-ASCII keys. Browser checkpoints are manual; there is no disk journal or server thread pool in Pages. The explorer presents snapshot-at-refresh TTL values; the visualizer animates deadlines. Each lab sample and chart displays data from its selected runtime.

## Pages and screenshots

Enable GitHub Actions as the Pages source in repository settings. A push to main builds the static dashboard, installs Chromium, runs the Playwright flow, captures desktop and mobile PNGs, and uploads the build. The deployed paths are screenshots/overview.png and screenshots/mobile.png. The same PNGs are available in the dashboard-screenshots workflow artifact. Running npm test after a frontend build writes them directly to docs/screenshots.

## Standalone copy

Open [cachex-demo.html](cachex-demo.html) directly in a desktop browser for an offline demonstration. This bundled copy uses the SVG latency chart. No dependency download or listener is needed. It includes the same six dashboard views and browser store. To regenerate it, run `npm --prefix frontend run build:offline` and then python3 scripts/standalone.py from the project root.
