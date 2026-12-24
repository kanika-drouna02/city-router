# City Router v1.0

A dependency-free C++17 routing engine on a synthetic city. No APIs, packages, or map downloads. The generator, command-line number parser, binary min-heap, searches, CSV/SVG writers, and tests are implemented in this repository.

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

## Map and routing model

Coordinates are local Cartesian meters, not latitude/longitude. A seeded xorshift32 generator creates a jittered street grid at roughly 100-meter spacing, missing north/south streets, and occasional diagonal avenues. Horizontal streets and a western spine guarantee a connected city. Side length is limited to 2..500. Seed zero uses RNG state 1. Fixed integer RNG operations make maps and queries reproducible; floating-point last bits can vary by platform.

All roads are undirected, with positive geometric lengths. Input coordinates snap to the nearest intersection by a linear scan, ties going to the lowest vertex ID. Displayed distance excludes the gap between each requested coordinate and its snapped intersection. Outside-map coordinates also snap to the nearest intersection.

Dijkstra uses zero heuristic. A* uses Euclidean distance to the goal, admissible and consistent by the triangle inequality. Both share the same search loop and handwritten binary heap. Improvements push fresh entries; obsolete entries are discarded when popped. The goal is accepted when removed from the heap. Equal priorities break ties by vertex ID. Different equal-length paths are allowed. The public graph contract requires finite coordinates and undirected Euclidean edges created through `connect`; arbitrary costs may invalidate A*'s heuristic. Search supports disconnected graphs and reports no route.

With lazy heap entries, worst-case search time is O((V+E) log(E+1)) and auxiliary space O(V+E). Map storage is O(V+E); coordinate snapping is O(V). No claim is made that A* always runs faster.

## Benchmark method

Each invocation pre-generates the same seeded query pairs, independently of the map generator's random consumption. Both algorithms receive every pair, including possible identical endpoints. Each code path warms up on every pair once. Measured repetitions alternate execution order by query and repetition. Each CSV row reports the median duration per algorithm; even-sized samples use the mean of the two central values. The summary averages these query medians. CSV counters describe one deterministic search, not the sum over repetitions.

`steady_clock` measures search allocation, heap operations, and route reconstruction. Map generation, snapping, warmup, result comparisons, CSV output, and rendering are excluded. Every measured pair is checked for agreement on distance. The SVG shows paired query medians in microseconds with a shared zero baseline. Query count is limited to 1..10000 and repetitions to 1..100; large combinations can take substantial time.

For comparisons, record compiler/version, build configuration, command, CPU/OS, and machine load. Run Release on an otherwise idle machine and repeat whole invocations. Seeds reproduce the workload, not wall-clock timings. Timer overhead and system noise dominate tiny routes. Alternating order reduces order bias but does not remove all cache or scheduling effects.

## Tests and extension points

Tests use explicit runtime checks, active in Release. They cover heap ordering, parsing and rejection, snapping, known paths, same-node queries, disconnected graphs, seed stability, and both algorithms against an independent Floyd-Warshall all-pairs oracle on three small cities. Every oracle-tested route is checked for valid edges and matching length.

`include/routing.hpp` separates graph, generator, heap, search, and render interfaces from the CLI/benchmark driver. Later versions can add contraction-hierarchy preprocessing alongside `search`, or add a cost policy for traffic/weather. A dynamic-cost version must keep costs nonnegative and use a proven lower-bound heuristic (or zero); preprocessing must be invalidated or customized when weights change. These features are not implemented in v1.
