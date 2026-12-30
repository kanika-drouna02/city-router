# TomTom live snapshot add-on 2.1 for city-router v1.4

This adds an optional **Python standard-library** network bridge. It does not replace or modify the C++ engine, install packages, use TomTom routing, or change your account/billing settings. C++ still computes every route locally on all 31,929 Jaipur nodes.

## Install into your F: project

Extract this add-on ZIP into:

```text
F:\std\PROJECTS\city-router-v1\city-router
```

The resulting files should include `tools\live_traffic.py`, `tests\test_live_traffic.py`, `tests\test_live_integration.py`, and this guide. The combined turn-directions update includes C++ files and requires the rebuild described in DIRECTIONS.md; src/routing.cpp is preserved. Python 3.9+ is required for the optional bridge; no pip packages are needed. Your existing executable and pinned `data\jaipur.osm` / `jaipur-restrictions.osm` files must be present.

From **CMD**, run:

```cmd
cd /d "F:\std\PROJECTS\city-router-v1\city-router"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
python tests\test_live_traffic.py
python tools\live_traffic.py --max-requests 3
```

The bridge first generates a baseline route, then asks for your free-account API key using **hidden input**. Paste the key into that local prompt and press Enter. Do not put it in the Python/C++ source, command arguments, CSVs, screenshots, or Git. An existing process-local `TOMTOM_API_KEY` environment variable can be used instead; it is not passed into child router processes.

On success, the bridge **automatically opens the final route SVG in your default SVG viewer/browser**, after writing the map and provenance files. It also prints the exact route SVG and manifest paths. Each invocation gets a new timestamped directory under `live-results/`. Failed fetches never open a previous map, overwrite a successful run or generate a baseline route labelled as live. If no viewer is available, the saved path is printed for manual opening. Use `--no-open` to save outputs without launching a viewer (for automated/headless runs).

## Two-pass sampling with one shared budget

```cmd
python tools\live_traffic.py --max-requests 3 --second-pass
```

With `--second-pass`, at most two initial targets are sampled, the C++ route is recalculated, and at most one previously unqueried eligible segment on that route is sampled. A final route uses the union of accepted observations. For a budget of five, the split is three then two. A budget of one performs only one sampling pass. Without the option, the original single-pass behavior remains.

`--max-requests` is a **whole-run cap**, never a per-pass cap. Both passes share a request counter checked before network access, including failed attempts. The total number of target lookups is also bounded by that number; cache hits do not create additional lookups. Previously attempted directed segments (including rejected observations) are excluded from pass two. Fewer requests may be made when cached data is available or no further eligible segments exist. A second pass cannot guarantee improved final-route coverage because a further detour may avoid those observations. The tool stops after at most two passes.

The existing `.live-state/usage.json` and cache are preserved. Limits remain **50 attempted requests/day and 1,000/month**, with no polling, retries, top-ups, or account changes. A quota/auth/network failure stops the run; no final live-labelled route is opened for a failed run.

## Coverage and route comparison

Each completed run prints and displays on the SVG route-distance percentages for observations fetched during the run, recent-cache observations, and baseline estimates. These three shares sum to 100%; model-capped observations are included under their original fetched/cache provenance. `route/coverage_summary.csv` stores these shares; `route/route_coverage.csv` retains each segment's cap, speed, and timestamps. This is route-distance coverage, not city-wide or node coverage.

The run directory contains:

- `comparison.svg`: dashed gray baseline and colored traffic-aware route together, with modeled distance/time and coverage. It has the same map projection as the route SVG.
- `comparison.csv`: original baseline model time, baseline **re-evaluated under the final frozen traffic**, and traffic-aware route time under that same snapshot. If a closure invalidates the baseline, the same-snapshot baseline time is blank and `traversable=0`.
- `route/route.svg`: the thin colored route, opened automatically as before.

For a fair time comparison, compare the latter two rows of `comparison.csv`. The original model time uses different assumptions. All times are estimates, not measured journey times. To open the comparison from CMD, substitute the printed run directory:

```cmd
start "" "live-results\run-YOUR-TIMESTAMP\comparison.svg"
```

## Offline reproducible replay (zero API requests)

New runs contain `replay-spec.json`, frozen traffic/closure CSVs and provenance. Replay them with:

```cmd
python tools\live_traffic.py --replay "live-results\run-YOUR-TIMESTAMP"
```

Replay does **not** ask for a key, invoke the traffic transport, read the live cache, or modify the usage ledger. It regenerates both routes and the comparison under a new `replay-...` directory. It checks SHA-256 hashes for the map, restriction supplement, routing executable and saved scenario/provenance CSVs before running, then verifies the exact resulting route-edge CSV against the saved route. Changed inputs are rejected. These hashes detect accidental changes; they are not authenticated signatures. Keep the same built executable for exact replay. For a different location, pass `--router` and `--osm` as usual.

Both Dijkstra and A* are warmed and benchmarked by the C++ engine on identical seeded queries (seed 42, 10 queries, 5 repeats per query), using the frozen scenario. See `route/benchmark.csv` and `route/benchmark.svg`. Replay remeasures timings, which naturally vary; it reproduces inputs, routes, and the workload. No API requests are included in algorithm timings. Saved observations are explicitly labelled **OFFLINE HISTORICAL SNAPSHOT**, not current live data, and their original retrieval times are preserved. Cache labels refer to the saved run, not present freshness. Runs generated by older add-ons without `replay-spec.json` cannot be replayed by this command.

## Turn-by-turn directions (C++ v1.5)

Rebuild the C++ engine with the directions update described in `DIRECTIONS.md`. Each calculated route writes `directions.txt`, `directions.csv`, `directions.svg`, and `directions_warnings.csv` beside its usual files. Helper 2.1 preserves the final TomTom route colors and background circles in the separate directions SVG and prints its path. These are static route instructions, without GPS/location tracking, lane guidance, or automatic rerouting. Generating them makes zero additional API requests. Offline replay reproduces the same direction rows from a compatible saved snapshot.

After a rebuild the executable hash changes, so old snapshots require the old executable for exact replay; new runs use the new hash. An older engine without directions still produces its normal route, but the manifest reports directions unavailable and advises a rebuild.

## Map coverage colors

| Color | Meaning |
| --- | --- |
| Blue | Accepted TomTom speed fetched in this run and used without a model cap |
| Purple | Accepted TomTom speed from the recent cache, used without a model cap |
| Yellow | Route segment still using the baseline speed estimate |
| Orange | TomTom input was lower priority than the C++ baseline cap: effective speed is model-capped |
| Gray | Other background road geometry, not a claim of live coverage or accessibility |

Only segments on the selected route receive traffic colors. Radius-5 circles mark TomTom-informed segments on the selected route. These circles are rendered behind the route and its outline at 50% opacity, preserving your current display settings. TomTom route sections retain your 2-pixel width. Use `--no-markers` to hide these circles. No off-route overlays are drawn. Closures still affect routing and remain recorded in the CSV audits. Your thin 2:1 route/outline styling and existing endpoint dots remain unchanged. Hover a colored route segment for its way ID, segment, direction and retrieval information.

The map reports the **distance percentage** of the selected route informed by TomTom (including model-capped observations), not a percentage of all graph nodes. Detailed per-step provenance, requested/effective speeds and timestamps are in `route/route_coverage.csv`; totals are also recorded in `live-manifest.json`. Unobserved roads are not painted as live. Capped records retain their fresh/cache origin in the CSV and tooltip. A route can be mostly or entirely yellow if it avoids the sampled roads; this does not mean the fetched data was ignored.

No extra API calls are needed for these overlays or for opening the map. Cached rows remain labelled cached. Retrieval time is still not the provider's unavailable measurement timestamp.

To choose other endpoints or an executable path:

```cmd
python tools\live_traffic.py --router build-local\city-router.exe --from 26.8900,75.7800 --to 26.9450,75.8400 --max-requests 5 --out live-results
```

Add these lines to your project's `.gitignore` (preserve existing entries):

```gitignore
.live-state/
live-results/
__pycache__/
```

## Free-use controls

- Keep the TomTom account on **Freemium**, without enabling a paid plan, billing/top-ups or other paid products. This helper cannot inspect or guarantee your account's billing state.
- Only the documented Traffic Flow Segment Data endpoint is called. There are no incident-details, routing, lane-data or account-management API calls.
- Default: **5 sampled targets** per invocation; `--max-requests` accepts **1..10**, with no continuous polling.
- Persistent local limits: **50 attempts/day and 1,000 attempts/month**, counted before sending, including failed requests and timeouts.
- Fresh cached observations are reused for at most **300 seconds**, without another request. Expired/future-dated/corrupt cache entries are not applied as current data.
- HTTP `429` blocks further new requests for the rest of the local UTC month. Authentication errors, network failures and other non-success statuses stop the run without automatic retry.
- The fixed HTTPS host validates TLS certificates and does not follow redirects. A process lock protects the ledger from concurrent runs.
- The ledger is `.live-state/usage.json`. Keep it; deleting it or copying the helper into separate projects resets/splits local accounting. Other applications and API keys may consume the account's shared free allowance; this tool cannot count them. Provider limits are authoritative.

TomTom's current public [pricing](https://docs.tomtom.com/pricing) lists a free allowance for Flow Segment Data without a credit card. Its [plan documentation](https://docs.tomtom.com/platform/documentation/my-tomtom/plans-balance-and-top-ups) states that Freemium blocks requests when the free allowance is exhausted. These are provider-controlled terms and can change; the local caps do not turn a paid account into a free one.

## What is actually live, and what is not

The bridge samples existing one-way segments of the baseline route, at least 30 meters long. It requests midpoint flow observations and conservatively checks:

- numeric fields and coordinates are valid;
- provider confidence is at least **0.8**;
- the query midpoint lies within **10 meters** of the returned polyline;
- the polyline's local orientation agrees with the requested segment (alignment at least **0.9**).

Accepted observations are labelled **APPROXIMATE_GEOMETRY_MATCH**. This is not provider-verified OSM/OpenLR conflation, and coordinate direction is not certified lane connectivity. Parallel roads, map differences and shifted display geometry can still affect a spatial estimate. Bidirectional OSM segments are deliberately not sampled, avoiding automatic assignment of one observed direction's speed to both directions. Rejected/low-confidence/direction-mismatched responses are reported and not applied.

Each accepted speed applies only to the selected original way/segment/direction; the bridge does not claim to update an entire provider fragment or all graph nodes. `roadClosure=true` becomes a closure for that selected segment. A zero speed without an explicit closure is reported as unsupported instead of inventing a closed road. The C++ profile still enforces barriers, turns and access, and caps requested speeds to the existing modeled baseline. Unobserved arcs retain their baseline estimates.

This is **partial live-snapshot routing**, not continuous, complete or lane-level live navigation. The snapshot is frozen before Dijkstra/A* run. No scheduled-condition evaluator or lane-level router is added by this add-on; those remain explicitly unsupported. The Flow response has no measurement timestamp, so the helper reports retrieval time and `provider_observation_utc=NOT_SUPPLIED`; retrieval/cache age is not proof of the measurement's age. Its [documented confidence and geometry fields](https://docs.tomtom.com/traffic-api/documentation/tomtom-maps/v1/traffic-flow/flow-segment-data) are used as filters, not completeness guarantees.

If no observation passes the checks, or the provider/quota/network fails, the helper saves diagnostics and stops. It does not silently substitute simulated data or label an unchanged baseline as a successful live fetch.

## Output files

Each timestamped run contains:

- `baseline/`: original C++ modeled route, before network access.
- `sampled-targets.csv`: exact selected OSM segments, directions and query coordinates.
- `live-observations.csv`: retrieval/cache status, confidence, raw reported speed/closure, approximate-match diagnostics, and timestamps.
- `live-traffic.csv`, `live-closures.csv`: canonical inputs passed into the existing frozen-scenario pipeline.
- `live-manifest.json`: source, data mode, request counts, applied/unobserved coverage, unsupported features, failures and route path.
- `route/`: C++ route/benchmark/constraint audits under that snapshot. The SVG and summary disclose partial live/model coverage and TomTom attribution.
- `route/route_coverage.csv`: source classification and applied speed for every selected directed route segment.

Do not share the cache, usage ledger or live location snapshots publicly without reviewing them. Credentials themselves are never saved by the helper. Review TomTom's applicable data-use and attribution terms for your use case.

## Validation and current status

Fourteen offline unit tests cover XML validation and DTD rejection, confidence/distance/direction filters, zero-speed/closure handling, caching/expiry, key exclusion, daily/monthly limits before transport, quota-stop behavior, network errors without retries, fixed-host/no-redirect behavior, and header-only CSVs. Coverage tests distinguish fetched/cached/capped/estimated segments, verify optional route circles and exclude off-route overlays, reject mismatched map coordinates or a closed route arc, and mock the default-viewer launcher without opening an app. The integration test against the real C++ executable verifies a shared three-request cap across two passes (2+1), unique queried segments, zero-request cache reuse, offline replay with exact route reproduction and no key/state/network access, snapshot-change rejection before routing, comparison consistency, and HTTP 429 during the second pass. Fixtures are explicitly labelled `TEST_FIXTURE_NOT_LIVE`. No browser was launched and no real HTTP request was made in these tests.

**No authenticated TomTom request was made during development**, because your key remains private on your machine. The first command above is your local authenticated check. An API rejection or lack of acceptable Jaipur observations is a reported failure, not a reason to enable paid usage or relax matching automatically.

Run the optional full-network integration check locally (all HTTP is mocked):

```cmd
python tests\test_live_integration.py --router build-local\city-router.exe --osm data\jaipur.osm
```
