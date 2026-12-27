# Jaipur OpenStreetMap snapshot

Data attribution: **© OpenStreetMap contributors**. The database is available under the **Open Data Commons Open Database License (ODbL) 1.0**. Source and attribution requirements: https://www.openstreetmap.org/copyright . License text: https://opendatacommons.org/licenses/odbl/1-0/ . These terms apply to the map data and derived databases; this file does not assign that license to the C++ source code.

- File: `jaipur.osm` (unmodified XML response, 4,231,554 bytes).
- Provider: OpenStreetMap via https://overpass-api.de/api/interpreter . Downloaded through the provider's query form.
- OSM base timestamp in the response: **2026-12-26T19:50:48Z**. This is the snapshot's data timestamp, not a guarantee of on-the-ground currency.
- Query bounding box, south/west/north/east: **26.885,75.775,26.950,75.845** (central Jaipur, Rajasthan, India).
- Exact query: `jaipur.overpass` alongside this file. It selects motor-road highway categories and all referenced nodes. Entire ways that intersect the box are returned, so some source coordinates may lie outside the box.
- SHA-256: `80759fc25fce81601eaac5c01522b223e6f5d6de186f4d8834bd37382b773f37`.
- Source objects: **35,112 nodes**, **7,993 ways**.
- After supported-road/access filtering: **31,929 road vertices**; largest weak component: **31,623 vertices**.
- Default retained graph: **5,000 vertices**, **10,225 directed arcs**. Vertices include original road-shape nodes and intersections; roads are not simplified.
- Full retained graph (`--nodes all`): **31,929 vertices**, **67,047 directed arcs**, including all supported road components. The largest weak component still has 31,623 vertices; full mode also retains the remaining 306.

The runtime importer reads the pinned snapshot offline. With a numeric node cap it retains the largest weak component, starts at the vertex closest to latitude 26.919 / longitude 75.818, and uses Dijkstra on undirected road geometry to select up to 5,000 vertices in increasing road-distance order. Ties use the internal vertex ID, assigned in ascending original OSM node-ID order. All original supported directed arcs between retained vertices are kept. This provides a connected central patch without replacing any road geometry with synthetic roads or adding reverse arcs to one-way streets. With `--nodes all`, the importer skips vertex selection and retains all supported road vertices and directed arcs, including disconnected components.

Keep this snapshot pinned for reproducible comparisons. Fetching the same query later may change geometry, node counts, directions, and benchmark results. Updating the data is a separate, optional maintenance step; building and running the program never contacts Overpass. See the project README for routing simplifications and crop-boundary effects.

## Turn-restriction supplement (v1.3)

`jaipur-restrictions.osm` is an unmodified, relations-only Overpass response. It contains **29 restriction relations** touching the source highway ways: **25 no-right-turn and 4 no-U-turn** relations, with **23 via-node and 6 via-way** movements. All referenced way IDs resolve in the original `jaipur.osm`; no road geometry or coordinates were replaced and no extra graph nodes were added.

The exact query is in `jaipur-restrictions.overpass`. It requests the historical date `2026-12-26T19:50:48Z` and finds restriction relations referring to the highway ways in the same box. The response's server `osm_base` metadata is `2026-12-27T14:12:04Z`; preserve that distinction rather than treating the server metadata as the requested historical date. The response and query are pinned locally for reproducibility.

Supplement SHA-256: `6ae9529caccbb129fec90883900360614c6ae1791b36739d5cf02101918cb160`.

The supplement has the same OpenStreetMap contributor attribution / ODbL terms as the road snapshot. Profile decisions and restriction applicability are reported in `jaipur-car-results/`, not edited into the source files. One relation's approach is on a private way excluded by the existing road filter; it is explicitly reported as inactive. All other 28 relations, including all six via-way restrictions, are compiled and enforced.
