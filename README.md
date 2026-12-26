# City Router v1.2

A dependency-free C++17 routing engine with a generated city and a real Jaipur OpenStreetMap dataset. Builds and runs entirely offline: no API calls, packages, or runtime downloads. The Jaipur snapshot was downloaded once and is bundled under `data/`. The generator, XML/command-line parsers, binary min-heap, searches, CSV/SVG writers, and tests are implemented in this repository.

## Build and run

Install CMake 3.16+ and a C++17 compiler. From this directory:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With GCC/Clang or a single-configuration generator:

```sh
./build/city-router --side 60 --seed 42 --queries 100 --repeats 5 --from 0,0 --to 5900,5900 --out results
```

With Visual Studio's default multi-configuration generator, run `./build/Release/city-router.exe` with the same options. With MinGW on Windows, add `-G "MinGW Makefiles"` to the first configure command in a fresh build directory, then use `./build/city-router.exe`. Release is the default for single-configuration generators; `--config Release` selects it for multi-configuration generators.

Open `results/route.svg` and `results/benchmark.svg` in a browser. `summary.txt` records configuration, snapped endpoints, route distance and timing summary. `route.csv` contains ordered route vertices; `benchmark.csv` contains paired median latencies, route distances, and work counters. `--help` lists options; invalid arguments return a nonzero status. Coordinates accept signed decimal notation (`x,y`), without whitespace or exponent notation. Quote output paths containing spaces.

An example run is included in `sample-results/`; see `VALIDATION.md` for the tested environment and checks.

## Real Jaipur benchmark: 5,000 vertices

After the same build commands, run from this directory:

```sh
./build/city-router --osm data/jaipur.osm --nodes 5000 --seed 42 --queries 100 --repeats 5 --from-latlon 26.9113,75.8194 --to-latlon 26.9239,75.8267 --out jaipur-results
```

On Visual Studio use `./build/Release/city-router.exe`; on MinGW use `./build/city-router.exe`. The shown latitude/longitude values are also the OSM-mode defaults, near Albert Hall and Hawa Mahal respectively. `--from`/`--to` remain available for projected meter coordinates; do not combine both coordinate formats for one endpoint. `--side` belongs to generated mode; `--nodes` belongs to OSM mode. The generated-city command above still works unchanged.

The bundled source has 35,112 OSM nodes and 7,993 ways. With a numeric node cap, the importer filters motor roads, finds the largest weakly connected road component, and takes the first 5,000 vertices by shortest **undirected road distance** from the intersection nearest 26.919,75.818. It then retains all original directed segments between selected vertices. Thus the default runtime graph has exactly 5,000 vertices, while the unmodified source snapshot remains available for audit or a larger run. A smaller source/component yields fewer vertices than the requested cap; the summary records actual counts. `--nodes` accepts 2..250000 or `all`.

To run on **all 31,929 supported road vertices**, including disconnected components, use:

```sh
./build/city-router --osm data/jaipur.osm --nodes all --seed 42 --queries 100 --repeats 5 --out jaipur-full-results
```

For PowerShell/MinGW, after rebuilding with `cmake --build build`, run:

```powershell
.\build\city-router.exe --osm data/jaipur.osm --nodes all --seed 42 --queries 100 --repeats 5 --out jaipur-full-results
```

Full mode retains **31,929 vertices and 67,047 directed arcs**. The largest weak component contains 31,623 vertices; the other 306 are retained in full mode as well. Numeric caps still select only from the largest component, so `--nodes 31929` alone would yield 31,623 vertices. Full mode does not invent connections between disconnected roads. Unreachable queries are counted in the summary and included in benchmark timings. The full and cropped graphs sample different query vertices, so their timing averages are not a comparison on identical endpoint pairs. Full mode reads the same pinned snapshot and needs no further download.

These are **road vertices, including bends and intersections**, not 5,000 distinct intersections. Selection is a connected central road-distance patch rather than a rectangular administrative area. The current selection spans roughly 26.901252..26.9371401 N and 75.7986384..75.8344956 E. It has 10,225 directed arcs; two-way segments contribute two arcs. Full source and query metadata, checksum, and attribution are in [data/README.md](data/README.md).

The handwritten OSM 0.6 XML reader handles node IDs, node coordinates, way references, and relevant road tags. It supports XML comments and both quote styles, rejects incomplete/error responses and missing road-node references, and never expands entities or external resources. It accepts `.osm` XML, not compressed PBF, has a 128 MiB input cap, and is a focused node/way reader rather than a general-purpose XML library.

OSM IDs define connectivity: crossing lines are not automatically joined. Supported motor-road categories include major roads, residential streets, service roads, living streets, and their links. Pedestrian-only categories and area polygons are excluded. The most specific `motorcar`, `motor_vehicle`, `vehicle`, or `access` tag controls access; `no`/`private` are excluded. `oneway=yes/1/true`, `oneway=-1/reverse`, roundabouts, and motorway default directions are respected; explicit `oneway=no/0/false` overrides implicit direction. Parallel duplicate arcs and zero-length segments are removed.

The local projection uses earth radius 6,371,000 m and origin 26.919,75.818: x is longitude offset times the origin-latitude cosine; y is latitude offset, both converted to radians and meters. Segment costs and A*'s heuristic use the same Euclidean projected metric, preserving admissibility. Distances are approximate local meters, not ellipsoidal geodesic distances. The SVG flips the y axis to render north up and includes OpenStreetMap attribution.

`route.csv` adds original OSM node IDs and latitude/longitude columns in OSM mode. The summary includes the input dataset, source/selected counts, projection, snapped geographical endpoints, snap gaps, and reachability counts. `benchmark.csv` adds `found` (1 or 0); unreachable distances are empty. Both algorithms must agree on reachability and on finite distances. Unreachable queries remain in the timing averages, so report their count when comparing performance. A weakly connected crop is not necessarily strongly connected: one-way roads and the cut boundary can make some directions unreachable. No reverse edges are invented to make those routes pass.

This is a road-geometry experiment. Turn restrictions, conditional or lane-specific access, barriers, temporary closures, and traffic are not modeled. Snapping chooses the nearest retained vertex without checking entrance/access suitability, and cropping can remove routes that leave and re-enter the patch. It is not a navigation-ready driving service.

## Map and routing model

In generated mode, coordinates are local Cartesian meters. A seeded xorshift32 generator creates a jittered street grid at roughly 100-meter spacing, missing north/south streets, and occasional diagonal avenues. Horizontal streets and a western spine guarantee a connected city. Side length is limited to 2..500. Seed zero uses RNG state 1. Fixed integer RNG operations make maps and queries reproducible; floating-point last bits can vary by platform. In OSM mode the seed controls benchmark queries, not the map or its deterministic subset.

Generated roads are undirected; imported roads can be directed. Both use positive geometric lengths. Input coordinates snap to the nearest retained road vertex by a linear scan, ties going to the lowest internal vertex ID (ascending OSM IDs for imported data). Displayed distance excludes the gap between each requested coordinate and its snapped vertex. Outside-map coordinates also snap to the nearest retained vertex; snap gaps are reported.

Dijkstra uses zero heuristic. A* uses Euclidean distance to the goal, admissible and consistent by the triangle inequality. Both share the same search loop and handwritten binary heap. Improvements push fresh entries; obsolete entries are discarded when popped. The goal is accepted when removed from the heap. Equal priorities break ties by vertex ID. Different equal-length paths are allowed. The public graph contract requires finite coordinates and valid Euclidean-length edges; `connect` creates an undirected pair and the importer creates directed arcs. Arbitrary smaller edge costs may invalidate A*'s heuristic. Search supports disconnected graphs and reports no route.

With lazy heap entries, worst-case search time is O((V+E) log(E+1)) and auxiliary space O(V+E). Map storage is O(V+E); coordinate snapping is O(V). No claim is made that A* always runs faster.

## Benchmark method

Each invocation pre-generates the same seeded query pairs, independently of the map generator's random consumption. Both algorithms receive every pair, including possible identical endpoints. Each code path warms up on every pair once. Measured repetitions alternate execution order by query and repetition. Each CSV row reports the median duration per algorithm; even-sized samples use the mean of the two central values. The summary averages these query medians. CSV counters describe one deterministic search, not the sum over repetitions.

`steady_clock` measures search allocation, heap operations, and route reconstruction. Map generation/import/subsetting, snapping, warmup, result comparisons, CSV output, and rendering are excluded. Every measured pair is checked for agreement on reachability and distance. The SVG shows paired query medians in microseconds with a shared zero baseline. Query count is limited to 1..10000 and repetitions to 1..100; large combinations can take substantial time.

For comparisons, record compiler/version, build configuration, command, CPU/OS, and machine load. Run Release on an otherwise idle machine and repeat whole invocations. Seeds reproduce the workload, not wall-clock timings. Timer overhead and system noise dominate tiny routes. Alternating order reduces order bias but does not remove all cache or scheduling effects.

## Tests and extension points

Tests use explicit runtime checks, active in Release. They cover heap ordering, parsing and rejection, snapping, known paths, same-node queries, disconnected graphs, seed stability, and both algorithms against an independent Floyd-Warshall all-pairs oracle on three small cities. Every oracle-tested route is checked for valid edges and matching length.

OSM fixture tests cover forward/reverse one-way roads, roundabouts and explicit overrides, access filtering/overrides, duplicate arcs, projection scale/orientation, largest-component selection, deterministic node caps, all-node mode retaining separate components, malformed input, 64-bit ID overflow, incomplete references, Overpass errors, and a directed Floyd-Warshall oracle including unreachable pairs. A separate CTest loads the real bundled Jaipur snapshot, checks both the 5,000-node cap and all 31,929 vertices, confirms the sample landmark route in both algorithms, and checks positive finite arc weights and endpoint snap gaps.

`include/routing.hpp` separates graph, generator, heap, search, and render interfaces from the CLI/benchmark driver. Later versions can add contraction-hierarchy preprocessing alongside `search`, or add a cost policy for traffic/weather. A dynamic-cost version must keep costs nonnegative and use a proven lower-bound heuristic (or zero); preprocessing must be invalidated or customized when weights change. These features are not implemented in v1.
