# City Router v1.5

A dependency-free C++17 routing engine for a generated city and a bundled Jaipur OpenStreetMap snapshot. The routing core, tests, and replay mode run fully offline. An optional script, `tools/live_traffic.py`, fetches traffic speeds from TomTom with a free API key. The key is entered at a hidden prompt and never saved.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The executable is at `build/city-router` (GCC/Clang/MinGW) or `build/Release/city-router.exe` (Visual Studio). Always benchmark a Release build. Run `--help` for all options.

## Generated city

```sh
./build/city-router --side 60 --seed 42 --queries 100 --repeats 5 --from 0,0 --to 5900,5900 --out results
```

Generated maps are jittered street grids in local meters. The same seed gives the same map and queries.

## Jaipur (OSM)

```sh
./build/city-router --osm data/jaipur.osm --nodes 5000 --seed 42 --queries 100 --repeats 5 --from-latlon 26.9113,75.8194 --to-latlon 26.9239,75.8267 --out jaipur-results
```

- `--nodes` takes 2 to 250000 or `all`. A number keeps the largest connected road component and selects a patch of that size around the city center. `all` keeps all 31,929 supported road vertices, including disconnected pieces.
- Vertices are road points (bends and intersections), not only intersections.
- Use `--from-latlon`/`--to-latlon` in OSM mode and `--from`/`--to` in generated mode. Don't mix them for one endpoint.
- Both algorithms must agree on reachability and distance for every query. Unreachable queries are counted and included in timings.
- Cropped and full runs sample different endpoints, so their timings are not directly comparable.

## Car routing

OSM mode uses `--profile car` by default. It applies turn restrictions, barriers, access rules, and a vehicle size limit. The default car is 1.8 m wide, 1.6 m high, and 1.5 t, set with `--car-width`, `--car-height`, and `--car-weight`. These are modeling defaults, not measurements.

The bundled data applies 28 turn restrictions and blocks 58 nodes and 174 directed arcs. Use `--profile geometry` to ignore restrictions and barriers as a baseline. Details are in [CAR_ROUTING.md](CAR_ROUTING.md).

## Static scenarios

`--closures` and `--traffic` load local CSV files that close directed segments and set fixed speeds. Both algorithms use the same frozen scenario. The included files are simulated, not real reports.

```cmd
build\Release\city-router.exe --osm data\jaipur.osm --nodes all --profile car --objective time --closures scenarios\jaipur-closures.csv --traffic scenarios\jaipur-traffic.csv --from-latlon 26.8900,75.7800 --to-latlon 26.9450,75.8400 --seed 42 --queries 100 --repeats 5 --out jaipur-scenario-results
```

- `--objective distance` finds the shortest permitted route. `--objective time` finds the fastest route under the speed model.
- Closures affect both objectives. Traffic affects the time objective and the reported ETA only.
- Physical distance and modeled time are reported separately.

Details of the CSV schema, assumptions, and heuristic are in [SCENARIOS.md](SCENARIOS.md).

## Live traffic (optional)

`tools/live_traffic.py` fetches speeds from TomTom using a free-account key. It respects the free-tier limits of 50 attempts per day and 1,000 per month. It uses two passes: it samples the initial route, recalculates, then samples the uncovered segments, all within one shared budget.

Outputs include `comparison.svg` and `comparison.csv` for the baseline and traffic-aware routes. A coverage report shows how much route distance uses fetched data, cached data, or estimated speeds.

Fetched results are saved as a scenario. Replay that scenario offline with no API requests. Run `python tools\live_traffic.py --help` for options.

## Outputs

- `summary.txt`: configuration, snapped endpoints and snap gaps, route distance and time, reachability, and average timings.
- `route.csv`: ordered route vertices, with OSM IDs and lat/lon in OSM mode.
- `route.svg`: the route on the network, north up, with OSM attribution. A `NO ROUTE FOUND` banner appears if no route exists.
- `benchmark.csv`: per-query median times, distance, `found`, and work counters (settled, relaxed, pushed).
- `benchmark.svg`: paired median times per query.
- Car and scenario runs add audit files: `rules.csv`, `barriers.csv`, `blocked_arcs.csv`, `route_edges.csv`, `scenario_edges.csv`.

If `route.svg` looks outdated after a rebuild, rerun the command and reopen the file.

## Algorithms

Dijkstra and A* share one search loop and a handwritten binary min-heap. Dijkstra uses a zero heuristic. A* uses straight-line distance to the goal for the distance objective, and that distance divided by the maximum allowed speed for the time objective. Both are admissible. Stale heap entries are skipped when popped.

## OSM import

The reader is a focused OSM XML parser. It handles nodes, ways, and restriction relations, and it rejects DTDs, incomplete files, and missing node references. It never expands entities or fetches external resources, and it caps input at 128 MiB. Compressed `.pbf` is not supported.

One-way rules, roundabouts, and motorway defaults are respected. Explicit `oneway=no` overrides the defaults. Zero-length segments are removed.

## Limitations

- Turn restrictions, lane-level access, closures, and traffic are modeled only as the static data supplied.
- Snapping picks the nearest retained vertex without checking whether it's a usable entrance. If that vertex is blocked, the car profile reports no route.
- Cropping can cut off routes that leave and re-enter the patch.
- Distances are approximate local meters, not geodesic distances.
- Timings include allocation and path reconstruction and are sensitive to machine load. Benchmark on an idle machine and repeat runs.

## Tests

The suite has eight CTests. They cover:

- Heap ordering, parsing, snapping, and disconnected graphs.
- Both algorithms against Floyd-Warshall oracles on small graphs.
- OSM fixtures for one-way rules, access, duplicates, and malformed input.
- Car rules against an independent Bellman-Ford oracle.
- Static scenarios, including closures and both objectives.
- The real Jaipur snapshot, with vertex counts and sample routes.

The tests need no network access and no API key.

## Data

The Jaipur snapshot is in `data/`. Source, download date, checksum, and attribution are in [data/README.md](data/README.md). The data is © OpenStreetMap contributors, ODbL 1.0.