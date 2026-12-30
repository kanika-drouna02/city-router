# Jaipur and outskirts: pinned larger map

This update adds geographic coverage. The routing algorithms, car model, turn-by-turn generator and C++17 dependency requirements are unchanged. Your existing v1.5 executable supports the new map; **no rebuild is required**.

## What expanded

| Item | Original central map | Expanded map |
| --- | ---: | ---: |
| Supported road vertices, `--nodes all` | 31,929 | **371,864** |
| Directed road arcs | 67,047 | **794,759** |
| Largest weak component | 31,623 | 370,557 |
| Applied car turn restrictions | 28 | **77** |

The query rectangle is south/west/north/east **26.760, 75.630, 27.080, 75.960**, approximately 36 km north–south by 33 km east–west near Jaipur. It includes substantially more of Jaipur, the airport/Jagatpura side, western suburbs and the Amer side. It is a rectangular road extract, not a claim to follow Jaipur's administrative boundary or cover the entire district. Complete ways and restriction members extend outside the rectangle; the exact source bounds are recorded in the manifest.

The response contains 403,670 OSM nodes, 83,577 ways and 80 restriction relations. After the existing road/access policy, 371,864 road vertices remain. Three restriction relations refer to ways excluded by the road/access filter; they remain explicitly inactive in `rules.csv`. There are 575 blocked profile nodes and 5,098 blocked directed arcs. No conditional restriction relation was present in this downloaded extract. Existing unsupported lane/scheduled guidance reports and conservative roundabout numbering behavior remain.

## Install

Extract `jaipur-expanded-map-update.zip` into:

```text
F:\std\PROJECTS\city-router-v1\city-router
```

Replace `tools/live_traffic.py` when prompted. The updated helper is version **2.2** and preserves your current circle radius, opacity, route width and directions auto-opening behavior. The package also adds `tools/run_expanded.py`, offline tests, this guide, and three files under `data/`:

- `jaipur-expanded.osm`: unmodified combined road/node/restriction response.
- `jaipur-expanded.overpass`: exact download query.
- `jaipur-expanded.manifest.json`: provider, snapshot/retrieval timestamps, bounds, SHA-256 and audited graph counts.

The original `data/jaipur.osm` and `jaipur-restrictions.osm` remain untouched. The live usage ledger/cache, API key handling, existing scenarios, executable and C++ source files are not replaced. Restrictions for the expanded map are embedded in its OSM file; **do not append the central map's supplement** and do not rename the new file to `jaipur.osm`.

## Open a longer offline route

From Windows CMD:

```cmd
cd /d F:\std\PROJECTS\city-router-v1\city-router
set "PATH=C:\msys64\mingw64\bin;%PATH%"
python tools\run_expanded.py
```

This runs the existing C++ engine on all 371,864 nodes, batches the uniform background SVG segments for display, and opens `expanded-results/directions.svg`. It makes **zero API requests**. The default endpoints are 26.8200,75.7800 to 27.0250,75.8500. The pinned extract produced a 33,416.6 m route with 578 route vertices and 54 grouped instructions, at 40.70 modeled minutes using estimated speeds. These are modeled values, not a measured journey time.

Choose your own endpoints:

```cmd
python tools\run_expanded.py --from 26.8350,75.8240 --to 27.0250,75.8500 --out my-expanded-route
```

Or use the pure C++ executable directly, without the optional Python wrapper:

```cmd
build-local\city-router.exe --osm data\jaipur-expanded.osm --nodes all --profile car --objective time --from-latlon 26.8200,75.7800 --to-latlon 27.0250,75.8500 --queries 10 --repeats 5 --out expanded-results
start "" "expanded-results\directions.svg"
```

Always use `--nodes all` for full coverage. The numeric `--nodes` option still has its original cap; `all` retains the complete larger graph, including disconnected components. Coordinates still snap to road nodes, and the reported start/end snap gaps matter. The engine does not guarantee connectivity for arbitrary endpoints or make private/barrier-blocked roads public.

## Live TomTom traffic on the larger map

The updated helper defaults to `data/jaipur-expanded.osm`. Its original default route endpoints are preserved; to demonstrate the wider area, pass longer-route endpoints:

```cmd
python tools\live_traffic.py --from 26.8200,75.7800 --to 27.0250,75.8500 --max-requests 3 --second-pass
```

Both passes share **at most three requests in total**. The existing limits remain 50 attempts/day and 1,000/month, with five-minute cache reuse, no polling, no retries, and stop-on-quota/error behavior. The account must remain on its free plan; the helper cannot count other applications' usage or inspect billing. No account settings are changed by this update. Loading a larger local map does not itself increase the API request count. Three observations still cover only a small part of the selected route; unsampled road speeds remain estimates. Existing approximate one-way geometry matching is not certified map conflation or lane traffic coverage.

The final directions SVG opens automatically as before. Uniform background segments are batched into one SVG path while retaining their exact coordinates and inherited styling. The helper streams the full-network audit CSV and keeps only route-relevant rows for traffic target selection and route comparison, to avoid retaining hundreds of thousands of dictionaries in memory. These changes do not change the calculated route or timing scope of the C++ benchmark.

Larger maps also produce larger audit files: `scenario_edges.csv` is approximately 113 MB for this snapshot, and a two-pass live run writes baseline, intermediate and final outputs. Each run can therefore take several hundred MB. Keep the runs needed for reproducible comparisons; preserve `.live-state/usage.json` so local request accounting is not reset. The runtime performs no further OSM downloads.

## Keep using the central map or replay an older run

```cmd
python tools\live_traffic.py --osm data\jaipur.osm --max-requests 3 --second-pass
python tools\live_traffic.py --replay "live-results\run-YOUR-TIMESTAMP"
```

Replay without `--osm` selects the registered map from the saved map checksum. Original central snapshots still use their pinned supplement; expanded snapshots use their embedded restrictions. Replay checks executable/map/input hashes and makes zero API requests. A different executable still requires the matching original binary for exact replay. Old scenario CSV selectors may refer to ways or segment ordinals that changed between source snapshots; do not assume every central scenario applies unchanged to the expanded file.

## Data source, reproducibility and attribution

- Download endpoint: https://overpass-api.de/api/interpreter . One combined query fetched roads, relevant restriction relations, and complete recursive member geometry.
- OSM base timestamp: **2026-12-30T19:25:00Z**. Retrieval timestamp: **2026-12-30T19:27:50.243237+00:00**.
- Uncompressed response size: **47,058,455 bytes**.
- SHA-256: **ccbbed8894a6345c35cb26faa7bf5366d83fe413da166d88d20634e050b5c131**.
- Original central snapshot remains pinned at its earlier timestamp. Because both data date and geographic extent changed, differences between routes or benchmark workloads should not be attributed solely to map size. Within each frozen snapshot, both algorithms still receive the same seeded queries, warmups and repeat count.

Map data: **© OpenStreetMap contributors**, [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). See [OSM copyright and attribution](https://www.openstreetmap.org/copyright). These terms apply to the map data/derived databases, not automatically to the C++ source code. Original OSM attribution remains on the SVGs. See the [Overpass public-service guidance](https://dev.overpass-api.de/overpass-doc/en/preface/commons.html) before any future maintenance download. Building and routing remain offline. Refreshing this query later changes the data and requires checksum registration and revalidation; the helper does not accept arbitrary unvalidated files.

## Offline checks

```cmd
python tests\test_live_traffic.py
python tests\test_expanded_map.py --osm data\jaipur-expanded.osm --results expanded-results
python tests\test_live_integration.py --router build-local\city-router.exe --osm data\jaipur-expanded.osm
```

The unit checks cover the existing request/cache/error limits, map registration and restriction sources, background batching and preservation of nonuniform styles, traffic provenance, directions overlays and launcher behavior. The map audit checks the source hash/counts, complete way and restriction-member references, full graph counts, directions distance/time partitioning, paired algorithm results and SVG layers. The full integration uses **mock traffic**, checks a common 2+1 request budget, cache reuse, exact route/directions replay with automatic map selection and no key/state/network access, snapshot-integrity rejection, comparison consistency and HTTP 429 stop behavior. It sends **no real TomTom requests**.
