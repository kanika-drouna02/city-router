# Static turn-by-turn directions (v1.5)

Every normal C++ route run now writes directions. The implementation is C++17 and uses only the standard library, the existing local OSM parser, and the computed route. No GPS, location permission, network request, downloaded map, or additional library is required.

## Build in your F: project

The update adds `include/directions.hpp`, `src/directions.cpp`, and `tests/directions_tests.cpp`, and updates `src/main.cpp` and `CMakeLists.txt`. The optional Python helper update is needed only to preserve TomTom colors in the separate directions SVG. Existing `src/routing.cpp` styling, map files, scenarios, live cache and request ledger are preserved.

After applying the update, from Windows CMD:

```cmd
cd /d F:\std\PROJECTS\city-router-v1\city-router
set "PATH=C:\msys64\mingw64\bin;%PATH%"
cmake --build build-local --parallel 4
ctest --test-dir build-local --output-on-failure
```

For a fresh compiler-independent build, use the normal project instructions: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`, `cmake --build build --config Release`, then `ctest --test-dir build -C Release --output-on-failure`. Visual Studio writes executables under `build/Release/`.

## Offline Jaipur example: all 31,929 road nodes

```cmd
build-local\city-router.exe --osm data\jaipur.osm --nodes all --profile car --objective time --from-latlon 26.8900,75.7800 --to-latlon 26.9450,75.8400 --queries 10 --repeats 5 --out directions-results
type directions-results\directions.txt
start "" "directions-results\directions.svg"
```

This run uses estimated speeds only and makes zero API requests. The usual static closure/traffic CSV options work without any change.

## Files in each route output directory

| File | Contents |
| --- | --- |
| `directions.txt` | Ordered readable instructions, cumulative distance, distance to the next instruction, total distance, modeled time for car routes, and reports. |
| `directions.csv` | One row per maneuver, including route index, physical/OSM node, geographic coordinates when available, way ID, road label, cumulative/leg distance, leg modeled time, angle, optional roundabout exit, instruction and detail. |
| `directions.svg` | Copy of the original route map with offset numbered maneuver markers and a full instruction list below it. Hover a marker for the instruction. The original `route.svg` remains unchanged. |
| `directions_warnings.csv` | Missing names, reference fallbacks, unresolved rules and unsupported/ambiguous guidance. An empty roundabout-exit CSV field means no ordinal was asserted. |

Distances partition the exact snapped-node route and use its existing segment lengths. Arrival has zero leg distance. Modeled leg times partition the route's frozen speed model; they are not observed travel times. Instructions begin at the snapped road node and do not invent a walking/driving connector from the originally requested coordinates. Snap gaps remain in `summary.txt`. Same-node routes produce one "Already at the snapped destination" instruction. Unreachable routes produce no false start/arrival instructions.

## Maneuver rules

- Prefer `name:en`, then `name`, then `ref`. Unnamed roads are identified by class and OSM way ID and reported; no missing name is invented. Character references are decoded for labels and escaped again correctly for CSV/SVG output.
- Merge consecutive segments sharing the same road identity, including separate OSM ways with the same name. A same-road bend with no outgoing choice is followed without an unnecessary turn instruction. A road-name change can produce a "Continue onto" instruction. Real junction turns are retained even when the road name stays the same.
- Estimate the signed angle from local path bearings, smoothing over at most 12 m on the same road and stopping at a junction. Less than 20 degrees is continue, 20–45 slight, 45–125 left/right, 125–165 sharp, and 165–180 U-turn. OSM coordinates are east/north; generated-map turns match that renderer's downward-positive y. These are geometric heuristics, not provider-certified maneuvers.
- Coalesce consecutive roundabout-tagged arcs into entry and exit instructions. Count distinct **available outgoing exit nodes** after entry, in route travel order, excluding closed/inaccessible and turn-restricted arcs using the actual route history. This is an available-exit ordinal under the snapshot, not a guarantee of agreement with physical signs. The approach/entry node is excluded from counting.
- Emit a roundabout ordinal only for a complete retained road graph, supported car-rule reports, an actual entry and exit, no repeated ring nodes, and no ambiguous split exits on one node. Cropped maps, starts/ends on the ring, unsupported rules and complex exits receive unnumbered guidance and a report. This conservative policy may withhold ordinals for a roundabout whose local geometry appears simple. Mini-roundabouts are explicitly reported as unsupported for specialized guidance.

There is no live position/progress, spoken output, automatic rerouting, lane selection, timed turn restriction evaluation, or reliable fork/slip-road sign interpretation. Directions describe the route the existing profile selected; they do not repair missing map rules. Use `rules.csv` and the new warning report to inspect gaps.

## With the existing TomTom helper

After rebuilding the C++ engine and installing helper 2.1:

```cmd
python tools\live_traffic.py --max-requests 3 --second-pass
```

The printed final `route` directory now includes the four directions files. `directions.svg` preserves the final TomTom route colors and background circles. Instructions are for the final route, not the initial baseline. The existing route SVG still opens automatically; open the printed directions SVG separately. Generating directions adds **zero requests** and leaves all live request budgets and cache rules unchanged.

Offline replay also regenerates matching directions and preserves the historical-snapshot labels. Rebuilding changes the executable hash: old snapshots correctly reject the new executable. Keep the old executable if you need exact replay of runs created before this update; new runs record the new hash.

## Verification

The test suite covers angle thresholds and orientation, same-name grouping, forced bends, junction turns, U-turns, unnamed/ref roads, escaping, distance/time partitioning, roundabout exit counts with closures and turn restrictions, cropped/ambiguous metadata, starts/ends on rings, singleton and unreachable routes, and SVG output. `jaipur-directions` tests all 31,929 retained road nodes and generates instructions for the longer Jaipur route. Direction generation and rendering occur outside algorithm benchmark timing.

The optional offline Python integration test uses mocked traffic only. It checks that final-route directions retain traffic colors, sum to the same route length/time, and reproduce exactly under offline replay. No real API calls are needed for verification.
