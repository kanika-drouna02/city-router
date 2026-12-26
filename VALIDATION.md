# Validation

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
