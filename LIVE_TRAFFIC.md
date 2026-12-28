# TomTom live snapshot add-on for city-router v1.4

This adds an optional **Python standard-library** network bridge. It does not replace or modify the C++ engine, install packages, use TomTom routing, or change your account/billing settings. C++ still computes every route locally on all 31,929 Jaipur nodes.

## Install into your F: project

Extract this add-on ZIP into:

```text
F:\std\PROJECTS\city-router-v1\city-router
```

The resulting files should include `tools\live_traffic.py`, `tests\test_live_traffic.py`, and this guide. No C++ source/header files are replaced. Python 3.9+ is required for the optional bridge; no pip packages are needed. Your existing executable and pinned `data\jaipur.osm` / `jaipur-restrictions.osm` files must be present.

From **CMD**, run:

```cmd
cd /d "F:\std\PROJECTS\city-router-v1\city-router"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
python tests\test_live_traffic.py
python tools\live_traffic.py --max-requests 3
```

The bridge first generates a baseline route, then asks for your free-account API key using **hidden input**. Paste the key into that local prompt and press Enter. Do not put it in the Python/C++ source, command arguments, CSVs, screenshots, or Git. An existing process-local `TOMTOM_API_KEY` environment variable can be used instead; it is not passed into child router processes.

On success, the bridge **automatically opens the final route SVG in your default SVG viewer/browser**, after writing the map and provenance files. It also prints the exact route SVG and manifest paths. Each invocation gets a new timestamped directory under `live-results/`. Failed fetches never open a previous map, overwrite a successful run or generate a baseline route labelled as live. If no viewer is available, the saved path is printed for manual opening. Use `--no-open` to save outputs without launching a viewer (for automated/headless runs).

## Map coverage colors

| Color | Meaning |
| --- | --- |
| Blue | Accepted TomTom speed fetched in this run and used without a model cap |
| Purple | Accepted TomTom speed from the recent cache, used without a model cap |
| Yellow | Route segment still using the baseline speed estimate |
| Orange | TomTom input was lower priority than the C++ baseline cap: effective speed is model-capped |
| Red dashed | Accepted TomTom closure; it must not be traversed by the selected route |
| Gray | Other background road geometry, not a claim of live coverage or accessibility |

Colored segments on the selected route identify its actual speed provenance. Sampled roads outside the final route are also marked, since rerouting can avoid the roads whose live data caused the change. Small sample dots help locate these short segments. Your thin 2:1 route/outline styling and endpoint dots remain unchanged. Hover a colored segment/sample dot for the way ID, segment, direction and retrieval information.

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

TomTom's current public [pricing](https://docs.tomtom.com/pricing) lists a free allowance for Flow Segment Data without a credit card. Its [FAQ](https://docs.tomtom.com/platform/documentation/status-and-support/faqs) states that exceeding free usage limits returns HTTP 429. These are provider-controlled terms and can change; the local caps do not turn a paid account into a free one.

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

Eleven offline unit tests cover XML validation and DTD rejection, confidence/distance/direction filters, zero-speed/closure handling, caching/expiry, key exclusion, daily/monthly limits before transport, quota-stop behavior, network errors without retries, fixed-host/no-redirect behavior, and header-only CSVs. Coverage tests distinguish fetched/cached/capped/estimated segments, display off-route closures, reject mismatched map coordinates or a closed route arc, and mock the default-viewer launcher without opening an app. An end-to-end fixture test against the real C++ executable verified three mocked observations, valid colored maps and per-segment reports, explicit `TEST_FIXTURE_NOT_LIVE` provenance, then a zero-request cached replay with identical selected route segments and cache-labelled coverage. No browser was launched and no real HTTP request was made in these tests.

**No authenticated TomTom request was made during development**, because your key remains private on your machine. The first command above is your local authenticated check. An API rejection or lack of acceptable Jaipur observations is a reported failure, not a reason to enable paid usage or relax matching automatically.
