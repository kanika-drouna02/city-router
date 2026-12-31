# Interactive local map viewer

The full Jaipur graph is too dense to explore comfortably as one fixed-size SVG. This adds `directions.html`: a self-contained page with the existing vector roads, traffic colors and directions, plus its own pan/zoom controls. It requires no server, API key, frontend library, npm install or C++ rebuild. It opens in your normal browser from disk.

## Install

Extract `city-router-map-viewer-update.zip` into `F:\std\PROJECTS\city-router-v1\city-router`, replacing the helper scripts. The update preserves the installed map snapshots, executable, local request ledger/cache and existing circle/route display settings. Helper version is now 2.3. `tools/map_viewer.html` must stay beside `tools/live_traffic.py` because it is the viewer template.

## Explore an existing run without requesting traffic again

```cmd
cd /d F:\std\PROJECTS\city-router-v1\city-router
python tools\view_map.py --latest
```

This finds the newest completed live or replay run, writes `route/directions.html`, and opens it. Failed/incomplete runs are skipped. It reads saved SVG/CSV/manifest files; it does not fetch traffic, ask for a key, change the cache, or modify request counters.

For a saved offline map:

```cmd
python tools\view_map.py --results expanded-results
```

For another specific folder, pass its path, e.g. `--results "live-results\run-YOUR-TIMESTAMP\route"`. Add `--no-open` to generate the HTML only. The command can be rerun after changing the template; it does not rerun the C++ search. Original SVG files remain unchanged.

## Controls

- **Mouse wheel:** zoom around the pointer, independently of browser page zoom, up to 512× relative to the whole-map view.
- **Drag:** pan the map. A touch screen can pan and pinch as well.
- **Double-click:** zoom closer at that position.
- **+ / − buttons:** zoom in or out at the center.
- **Fit route:** frame the calculated path; **Whole map:** show the entire saved network.
- **Click a direction or its numbered marker:** center on that maneuver at a closer scale.
- **Road visibility:** adjust contrast. Roads are brighter than in the original SVG and retain a thin display width at deeper zoom.
- **Show maneuver numbers:** hide/show the numbered labels. Overlapping labels are reduced at wider views; the selected maneuver remains visible.
- With the map focused: **+ / −**, **arrow keys**, **R** to fit the route and **M** for the whole map.

The map takes the main viewport while the instructions scroll separately in a sidebar. Route and TomTom colors come from the saved SVG. Background TomTom circles and endpoint dots stay at readable display sizes as you zoom, so large bubbles do not cover the route at street scale. Route-distance coverage shares remain visible when present in the saved run. Data reports, static SVG and plain-text directions are linked from the sidebar. Road names are available in the directions; this is a local road-geometry viewer, not an online basemap with labels for every street.

## Future runs

Both normal commands now automatically open the HTML viewer instead of the static SVG:

```cmd
python tools\run_expanded.py
python tools\live_traffic.py --max-requests 3 --second-pass
```

The original `directions.svg`, `route.svg`, CSVs and text files are still produced. Existing `--no-open` behavior is preserved. Traffic requests retain the same shared per-run, daily and monthly limits. Generating/opening the viewer adds **zero API requests**, makes no map downloads, and does not use live location. Traffic reflects the saved snapshot; it does not continuously refresh or forecast future conditions. Replay and fixture modes are explicitly labelled.

The generated page embeds all its map geometry and instructions. It does not load online map tiles, scripts, fonts or libraries. A restrictive content security policy blocks external resources, and the generator strips unsupported SVG elements/events. Direction text is inserted as text rather than executable HTML. The normal attribution links open only if clicked. Sharing the HTML also shares that saved route; the separate static-export links require the neighboring files.

Generated HTML is placed beside the existing results, so `/live-results/` and `/expanded-results/` ignore rules also cover it. Commit the template/helper/test source files, not generated results. Original OSM contributor/ODbL attribution and TomTom credit, where relevant, remain visible.

## Verification

```cmd
python tests\test_live_traffic.py
python tests\test_map_viewer.py
```

There are 16 existing live/helper checks and four viewer checks. They cover original geometry/style preservation, instruction/coordinate correspondence, saved traffic/replay/fixture labels, coverage reporting, unreachable outputs, script/event escaping and no external assets. Saved-data integration checks verify HTML generation for final routes and zero-request replay, alongside the existing shared-budget/cache/quota behavior. All traffic in these integration checks is mocked.

For developers who already have Node, `node tests/test_map_zoom.js` additionally checks aspect-correct fitting, cursor anchoring, 512× clamping, pan direction/scale, route extrema and single-node bounds. Node is optional for testing and is not needed to generate or use the viewer. Native browser interaction was not automatically verified in this environment.
