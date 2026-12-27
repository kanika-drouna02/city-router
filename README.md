# City Router v1.2

A dependency-free C++17 routing engine for a generated city and a bundled Jaipur OpenStreetMap snapshot. It runs fully offline. The XML reader, heap, searches, CSV/SVG writers, and tests are all in this repository.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Binaries are in `build/` (GCC/Clang, MinGW) or `build/Release/` (Visual Studio). Always benchmark a Release build.

## Generated city

```sh
./build/city-router --side 60 --seed 42 --queries 100 --repeats 5 --from 0,0 --to 5900,5900 --out results
```

The map is a jittered street grid in local meters. The same seed always gives the same map and queries.

## Jaipur (OSM)

```sh
./build/city-router --osm data/jaipur.osm --nodes 5000 --seed 42 --queries 100 --repeats 5 --from-latlon 26.9113,75.8194 --to-latlon 26.9239,75.8267 --out jaipur-results
```

`--nodes` takes 2 to 250000 or `all`. With a number, the importer keeps the largest connected road component and selects a patch of that many vertices around the city center. With `all`, it keeps every supported road vertex (31,929 in the bundled file), including disconnected pieces.

Notes:
- Vertices are road points (bends and intersections), not only intersections.
- Both algorithms must agree on reachability and distance for every query. Unreachable queries are counted and included in timings.
- Cropped and full runs sample different endpoints, so their timings are not directly comparable.
- Use `--from-latlon` and `--to-latlon` in OSM mode, and `--from` and `--to` in generated mode. Don't mix them for one endpoint.

## Outputs

- `summary.txt`: configuration, snapped endpoints and snap gaps, route distance, reachability counts, and average timings.
- `route.csv`: ordered route vertices (with OSM IDs and lat/lon in OSM mode).
- `route.svg`: the route on the network, north up, with OSM attribution.
- `benchmark.csv`: per-query median times, distance, `found`, and work counters (settled, relaxed, pushed).
- `benchmark.svg`: paired median times per query.

## Algorithms

Dijkstra and A* share one search loop and a handwritten binary min-heap. Dijkstra uses a zero heuristic. A* uses straight-line distance to the goal, which never overestimates because every road's length is at least the straight-line distance between its ends. Both use the same projected metric. Stale heap entries are skipped when popped.

## OSM import

The reader handles node and way elements, comments, and quoted attributes. It rejects DTDs, incomplete files, and missing node references, and it caps input at 128 MiB. It doesn't expand entities or fetch external resources. Only compressed `.pbf` is unsupported; `.osm` XML is the input format.

Supported roads include major roads, residential and service streets, living streets, and their links. Access tags (`motorcar`, `motor_vehicle`, `vehicle`, `access`) are applied in that priority order. One-way rules, roundabouts, and motorway defaults are respected, and an explicit `oneway=no` overrides the defaults. Duplicate arcs and zero-length segments are removed.

## Limitations

- Turn restrictions, lane-specific access, barriers, closures, and traffic are not modeled.
- Snapping picks the nearest vertex without checking whether it's a usable entrance.
- Cropping can cut off routes that leave and re-enter the patch.
- Distances are approximate local meters, not geodesic distances.
- Timings include allocation and path reconstruction, and they're sensitive to machine load. Run on an idle machine and repeat runs before drawing conclusions.

## Tests

- Heap ordering, parsing, snapping, same-node queries, and disconnected graphs.
- Both algorithms checked against a Floyd-Warshall oracle on small graphs.
- OSM fixtures for one-way rules, roundabouts, access, duplicates, projection, component selection, malformed input, and unreachable pairs.
- A CTest that loads the real Jaipur snapshot, checks the 5,000 and 31,929 vertex counts, and confirms the sample route in both algorithms.

## Data

The Jaipur snapshot is in `data/`. Source, download date, checksum, and attribution are in [data/README.md](data/README.md). The data is © OpenStreetMap contributors, ODbL 1.0.