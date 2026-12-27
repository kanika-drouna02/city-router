# Static closure and traffic scenarios

Scenarios are local, deterministic inputs compiled once before warmup. Every benchmark query and both algorithms use the same frozen graph and speeds. There are no timers, background updates, live API calls, departure-time rules or random traffic factors. The included Jaipur examples are **simulated**, not real-world observations.

## Run from Windows CMD

From the project directory, after configuring CMake:

```cmd
cmake --build build -j 2
ctest --test-dir build --output-on-failure
build\city-router.exe --osm data\jaipur.osm --nodes all --profile car --objective time --closures scenarios\jaipur-closures.csv --traffic scenarios\jaipur-traffic.csv --from-latlon 26.8900,75.7800 --to-latlon 26.9450,75.8400 --queries 100 --repeats 5 --out jaipur-scenario-results
start "" "jaipur-scenario-results\route.svg"
```

Use `--objective distance` for the shortest permitted route. Omit both CSV arguments for a baseline; use either one independently or both together. These options and the time objective require OSM car mode. Generated and geometry modes keep their existing distance behavior.

## Closure CSV

```csv
way_id,segment,direction,reason
1546907264,11,both,Simulated roadworks on the selected segment
```

- `way_id`: original positive OSM way ID, not an internal arc ID.
- `segment`: zero-based index between consecutive original way references, or `*` for every retained segment of the way. Segment zero connects the way's first and second nodes. `route_edges.csv` exposes these indices.
- `direction`: `forward`, `backward` or `both`, relative to the original OSM way-reference order. It does not mean compass direction. A one-way road may have only one matching arc even with `both`.
- `reason`: descriptive text, optionally empty. It is audit metadata, not a rule or schedule expression.

A closed arc is removed from every copy in the turn-history graph, for both objectives. It is not merely assigned a large penalty. Other directions/segments remain open unless selected. The original geometry nodes remain in the map; blocked/disconnected endpoints can yield no route.

## Traffic CSV

```csv
way_id,segment,direction,speed_kph,reason
862509168,*,both,8,Simulated slow corridor
1546907264,*,both,5,Simulated congestion near roadworks
```

Selectors have the same meaning as in the closure file. `speed_kph` is a finite decimal greater than zero and at most 300. Zero is rejected: represent a stopped/closed segment with a closure. Each request is capped to that segment's baseline modeled speed. Requested and effective speeds are exported separately, with a count of capped requests. Traffic can slow a segment but cannot exceed its configured baseline, reopen a closure, or override a barrier, access restriction or turn rule.

Closure and traffic rows may target the same arc; the closure always wins. Overlapping selectors **within** either file are rejected rather than depending on row order. A selector matching no retained directed arc fails explicitly. This catches many typos, wrong directions and mismatched crops. Selectors are tied to the pinned map: changing source geometry can change segment indices even when way IDs remain the same. Audit the source node IDs when updating data.

The handwritten CSV parser supports UTF-8 (optional BOM), CRLF/LF, quoted fields, doubled quotes, embedded quoted newlines, blank lines and comment lines beginning with `#`. Headers and column counts are strict. A reason containing a comma must be quoted. Each file is limited to 16 MiB and 100,000 data records. Error record numbers refer to parsed nonblank/noncomment records, including the header.

## Baseline speed assumptions

With no traffic file, each segment receives an assumed class speed capped by a supported numeric OSM `maxspeed` value. The same baseline is also used as the cap for scenario speed requests.

| Road category | Assumed speed (km/h) |
| --- | ---: |
| motorway | 90 |
| trunk | 60 |
| primary | 50 |
| secondary | 40 |
| tertiary | 35 |
| unclassified and link roads | 30 |
| residential | 25 |
| service | 15 |
| living street | 10 |

These are explicit simulation defaults, not statutory Jaipur speed limits or measured traffic. More specific motorcar/motor-vehicle speed tags take precedence, with directional values before the corresponding nondirectional value, then generic directional/generic maxspeed. Plain numeric km/h values and `km/h`, `kph`, and `mph` suffixes are supported. Numeric values cap the assumed class speed; they do not increase it. Unsupported/nonnumeric maxspeed tags and conditional speed tags are disclosed in the speed-source audit and fall back to the class model. No country-zone or time-dependent speed interpreter is claimed. OSM's documented convention is that a numeric [maxspeed](https://wiki.openstreetmap.org/wiki/Key:maxspeed) is in km/h unless another unit is supplied.

Modeled segment time is `length_m * 3.6 / effective_speed_kph`. The model includes no junction/signal delay, acceleration, queues, parking/entrance time, turn penalty or off-network snap gap. All estimated times are labelled as modeled; they are not a navigation ETA guarantee.

## Correct cost units and A*

The raw map and each source car arc retain physical length in meters. The prepared history-state edges use meters for `distance`, or segment seconds for `time`. A returned result stores physical distance, modeled duration, and the selected objective cost separately. Both metrics are accumulated from the exact selected source arcs.

For distance, A* uses straight-line projected distance. For time, it uses that distance divided by the **maximum effective speed of all currently allowed arcs**. Every traversed edge's time is at least its length divided by this maximum speed, so the heuristic is a consistent lower bound. If all arcs are closed, the scale is zero. Dijkstra uses zero heuristic. Neither search changes weights or scenario inputs while running.

The scenario is prepared from the unmodified baseline, preserving the existing turn automaton. It cannot be applied twice to an already-frozen router. Baseline objects remain reusable for comparisons. No restrictions or barrier decisions are relaxed by speed updates.

## Outputs and reproducibility

- `summary.txt`: objective/unit, input paths, selected rows/arcs, capped requests, heuristic scale, estimated trip time, and the usual map/profile/workload metadata.
- `route.svg`: shortest/fastest heading, physical km and modeled minutes, thin yellow line and small endpoint dots.
- `route.csv`: ordered physical route nodes, with original OSM IDs and coordinates.
- `route_edges.csv`: exact source arcs, lengths, baseline/effective speeds, and segment seconds.
- `scenario_edges.csv`: all retained directed arcs with profile permission, closure/allowed flags, baseline/requested/effective speeds, modeled seconds for allowed arcs, speed source and exclusion reason. Geometry still includes closed/blocked roads, so consult these flags.
- `closures_snapshot.csv`, `traffic_snapshot.csv`: canonical exports of the parsed input records used to prepare the run. Comments/formatting are omitted; semantic values and reasons are retained. Reuse these snapshots against the same pinned map to reproduce the scenario.
- `benchmark.csv`: paired CPU latencies in microseconds, selected cost and its unit (`m` or `s`), physical distance and modeled seconds. The original `distance` column is Dijkstra's distance; A* metrics have explicit separate columns. Equal-time solutions may have different distances, so algorithms are compared on reachability and selected cost, then each result is independently validated.

Unreachable metrics are blank in CSV and counted in the summary. Their searches remain included in timing aggregates. Scenario parsing/compilation, route validation and CSV/SVG writes are outside the timer. Search allocation, reconstruction and selected-route metric accumulation are included. Same seed and node selection produce identical endpoint pairs across baseline/scenario and objective runs; timing values remain system-dependent.

## Included Jaipur demonstration

All runs use all **31,929 nodes**, the existing car rules/barriers, and endpoints 26.8900,75.7800 to 26.9450,75.8400. The scenario selects **one closed directed arc and 38 speed overrides**. Only one direction exists on the selected closure segment.

| Inputs / objective | Distance | Modeled trip time |
| --- | ---: | ---: |
| Baseline / fastest | 11.37 km | 15.73 min |
| Closures + traffic / shortest | 10.88 km | 23.40 min |
| Closures + traffic / fastest | 11.55 km | 16.82 min |

The fastest route trades a longer distance for a lower modeled duration. Slowdowns/closures do not improve the optimum relative to the matching baseline objective. The included `jaipur-baseline-time-results/`, `jaipur-scenario-distance-results/` and `jaipur-scenario-results/` record actual runs. Each 100-query benchmark has both algorithms agreeing on every result, with 96 reachable and 4 unreachable queries for these inputs.

Tests verify the distinction between shortest and fastest routes, rerouting under congestion, directed closures, all turn-history copies, overlap/no-match rejection, invalid speeds, speed caps, preservation of base access rules, all-closed graphs and baseline immutability. An independent all-pairs oracle checks both algorithms and heuristic consistency on small weighted history graphs. The real-data test validates 400 paired objective/scenario queries on the full graph. Live feeds, scheduled closures, conditions that change during travel, and lane-level routing remain later work.
