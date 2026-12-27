# Validation

## v1.4: frozen closure and traffic scenarios

Release build with GCC 15.2.0 and all **eight CTests passed**, including the existing routing/OSM/car tests, updated thin-line/dot SVG checks, a static-scenario unit suite, and full-graph scenario integration. Scenario tests cover CSV quoting/BOM/CRLF/comments/malformed rows, valid direction/segment selectors, closure propagation through all history states, speed caps, baseline immutability, all-closed graphs, distinct distance/time objectives and an independent all-pairs cost/heuristic oracle.

The full Jaipur scenario integration validates **400 paired queries** across baseline/scenario and distance/time objectives, all on the same 31,929 physical nodes. Existing 28 active turn restrictions and 58 blocked profile nodes remain in force. The example closes one additional directed arc and selects 38 speed overrides; scenario totals are 175 blocked arcs and 66,872 allowed arcs. Three separate 100-query / 5-repetition CLI benchmarks passed all cost and route-replay checks, each with 96 reachable / 4 unreachable queries.

The long-route demonstration produced baseline-fastest 11,369.2 m / 15.7263 modeled minutes; scenario-shortest 10,875.3 m / 23.4008 modeled minutes; scenario-fastest 11,545.6 m / 16.8229 modeled minutes. Inputs are explicitly simulated, not live traffic or closure reports. Timings are illustrative machine observations; the model's trip seconds are separate from benchmark CPU microseconds.

The original generated-city endpoints, distances and work counters still match all 100 v1.0 sample queries. The user's selected 2:1 outline/route width and dot-only endpoints are now maintained in the renderer. Original OSM snapshots are unchanged; no runtime network dependency was added.

Replaying the canonical closure/traffic snapshots with a different repetition count reproduced every query endpoint, reachability flag, physical/time/objective metric, work counter, selected route segment, and audit CSV exactly (CPU timings excluded). An independent standard-library audit verified all 67,047 arc records per run, speed/time arithmetic, exclusion of closed/profile-blocked arcs, route continuity and totals, objective units, blank unreachable CSV metrics, SVG validity and the thin-line/dot style across all three demonstrations. Invalid scenario/mode combinations and missing inputs returned error status 1.

## v1.3.1: visible route overlay

The SVG renderer now uses a fixed display canvas, a 7-pixel yellow route with a dark halo and non-scaling stroke, START/END markers, and a route-distance heading. A dedicated regression test checks visibility width, all route coordinates inside the map, drawing order above roads, north-up orientation, and a prominent no-route message.

The full-graph car route from 26.8900,75.7800 to 26.9450,75.8400 was regenerated in `jaipur-long-route/`: 10,708.060727 m across 339 vertices. These route points existed before the rendering fix; the new output makes the overlay conspicuous at full-map scale. SVG/XML and route-coordinate checks verify the regenerated file; no algorithm or road-policy changes were made.

## v1.3: turn restrictions, barriers, car profile

Release build with GCC 15.2.0 and all **five CTests passed**. The additional tests cover static node/via-way restrictions, multi-via sequences, only-turn continuation constraints, vehicle exceptions and mode overrides, same-way U-turn handling, distinct parallel ways, barrier/access/locked policies, directional permissions, car dimensions, conditional/incomplete-rule rejection, and comparison with an independent finite-history/Bellman-Ford oracle.

The full Jaipur car run uses the unchanged 31,929-node road geometry plus the pinned 29-relation supplement. It applies **28 restrictions** (all six via-way restrictions); relation 21169525 is inactive because its approach way 1546262037 is private and excluded by the source-road filter. There are 228 barrier-tagged retained nodes, 58 blocked nodes, 174 blocked arcs, 66,873 allowed geometry arcs, and 31,991 prepared routing states.

The Release run used `--nodes all --profile car --seed 42 --queries 100 --repeats 5`. Both algorithms agreed on all warmup/measured queries: 96 reachable and 4 unreachable. Every returned route was independently replayed against permissions and turn-pattern matching outside the timer. The landmark route is still 2,005.318397 m / 49 physical nodes. Outputs are in `jaipur-car-results/`, including relation/barrier/blocked-arc diagnostics and exact route segments.

The real-data test also found 27 restriction-pattern endpoint cases where the geometry-only route fails car validation; the car search returned a valid alternative or no route. A separate same-seed, same-node geometry baseline confirmed **10 of the 100 routes become longer** under the car rules, with no newly unreachable pairs for this workload. The generated-city regression preserved the original 100 query endpoints, distances, and search counters.

A repeat full-car run reproduced every query endpoint, finite distance, reachability flag, and search counter. Its route, exact route segments, relation reports, barrier reports, and blocked-arc reports were byte-identical to the included run. Both new SVGs passed XML parsing. The 5,000-node car-mode smoke run also passed (3 active restrictions, 12 blocked nodes, 44 blocked arcs); overlap/failure-link behavior is covered by the independent history oracle tests.

Timing observations are illustrative on this machine; concurrent verification work was running during some measurements. No cross-version speedup claim is made. The implementation remains static and conservative: lane guidance, time-aware conditions, closures, and traffic are not implemented. MSVC and Clang remain untested.

## v1.2: all Jaipur road nodes

Release build and all three CTests passed with GCC 15.2.0. Tests now include all-node mode preserving a separate road component and its directions, an independent directed oracle on the full fixture, unchanged numeric-cap behavior, and real-data checks for exactly 31,929 full-graph vertices and finite positive arc weights.

The full-data run used `--nodes all --seed 42 --queries 100 --repeats 5`. It retained 31,929 vertices and 67,047 directed arcs, including the 306 vertices outside the largest weak component. Both algorithms agreed for every warmup and measured pair: 96 reachable queries, four unreachable. The sample landmark route remains 2,005.318397 m with 49 vertices. Outputs are in `jaipur-full-results/`.

Numeric caps still use the largest weak component; `--nodes all` explicitly retains every supported component. The 5,000-node mode and the full mode use different random endpoint pairs because they have different vertex counts; their averages should not be treated as a controlled same-endpoint comparison. Timing observations remain specific to this run and system.

## v1.1: real Jaipur

Built with the same Windows / GCC 15.2.0 / MinGW Makefiles Release toolchain. All three CTests passed: original routing tests, OSM importer fixtures with a directed all-pairs oracle, and the bundled Jaipur integration test.

The real-data run used the pinned `data/jaipur.osm` snapshot, node cap 5,000, seed 42, 100 paired queries, and 5 repetitions. Result: 5,000 selected vertices, 10,225 directed arcs, and a 2,005.318397 m sample route with 49 vertices. All algorithm pairs agreed: 99 queries were reachable and one was unreachable. The preserved one-way directions and crop boundary are allowed to produce unreachable pairs; these are counted and included in timing aggregates.

The included `jaipur-results/` contains the actual CSV, SVG, and summary files. Timing values are illustrative observations on this machine, not a claim that another system will reproduce them. MSVC and Clang have not been tested.

Additional checks passed:

- Repeat Jaipur run: all query endpoints, reachability flags, finite distances, and search counters matched; exported route CSV was byte-identical.
- Independent standard-library XML audit of the source: all 48 exported route segments exist on permitted source ways in the correct direction, and their projected lengths sum to the reported route distance.
- Jaipur route and benchmark SVGs parsed as XML; the map includes attribution and a north-up transform.
- A two-node one-way fixture exercised unreachable CLI routes, blank unreachable CSV distances, and the no-route SVG message. Invalid geographic-mode usage and a zero node cap returned status 1.
- Generated-city regression: all 100 original query pairs, distances, and search counters matched the v1.0 sample exactly.

## v1.0: generated city

Built and exercised on Windows with MSYS2 GCC 15.2.0, CMake 4.4, MinGW Makefiles, Release configuration. MSVC and Clang portability is intended but was not tested in this environment.

- CMake configure and build: passed.
- CTest: passed (heap, parser, routing edge cases, reproducibility, independent Floyd-Warshall oracle, reconstructed path validation).
- Sample workload: side 60, seed 42, 100 queries, 5 repetitions; both algorithms agreed on every measured distance.
- Independent repeat with one repetition: query endpoints, distances, and all search counters matched the sample CSV exactly.
- Both sample SVGs parsed successfully as XML with an SVG root.
- Invalid query counts and unsupported option syntax returned error status 1.

The included `sample-results` is an example run, not a portable performance claim. Its timings were collected while automated checks were also running and should not be used as an isolated-machine baseline. Rerun the documented benchmark on the target system for performance comparisons.

The older `C:\mingw` compiler on this machine could not start due to a Windows DLL relocation error. Validation instead used the installed `C:\msys64\mingw64` toolchain. If both exist on PATH, place the newer toolchain first before configuring a fresh build directory.
