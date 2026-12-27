# Static car routing

The car profile enforces supported map rules for a generic through-traveling car. Since v1.4 it supports both **distance in projected meters** and **modeled static travel time in seconds**, with optional local closure/traffic CSVs. It uses only C++17 and the pinned local OSM files; no network calls occur at build/run time. See [SCENARIOS.md](SCENARIOS.md) for the speed model and frozen scenario format.

## Road identities and turn history

Each directed arc retains its original OSM way ID, segment index within that way, direction, and a stable internal arc ID. Distinct parallel ways are preserved even if they have the same endpoints. This is necessary because a restriction can apply to one way but not another.

Restriction relations can live in the road XML or a separate relations-only XML passed with `--restrictions path`. The bundled Jaipur command automatically loads `jaipur-restrictions.osm` beside `jaipur.osm`; it refuses to run Jaipur car mode if that supplement is missing. Other custom maps may contain zero relations, so a zero count is reported rather than interpreted as proof that no real-world restrictions exist.

Supported static restrictions include `no_left_turn`, `no_right_turn`, `no_straight_on`, `no_u_turn`, `no_entry`, `no_exit`, and the corresponding supported `only_*` turn types. Via-node and ordered via-way movements are compiled to directed segment sequences. `no_entry`/`no_exit` support their multiple-from/multiple-to cardinalities. Car-specific restriction tags override broader vehicle/generic tags; car vehicle exceptions in `except` are honored. Deprecated car-specific relation types are accepted as well. Same-way U-turn restrictions distinguish reversing along the incoming segment from continuing forward.

A prefix automaton with failure links preserves overlapping relevant histories. A `no_*` sequence cannot be completed. An `only_*` sequence constrains each required continuation, including exits along a via way. The physical node plus relevant history forms a routing state. Irrelevant histories merge back into the ordinary node state. Both Dijkstra and A* search the same prepared graph and accept any legal state at the physical destination. The Euclidean heuristic remains admissible because every transition retains its original geometric length and policies only remove movements.

Via-way expansion supports simple directed traversals of ordered, distinct connecting ways. Repeated/overlapping via-way members are rejected; an expansion exceeding 4,096 segments/patterns fails explicitly. This is not an interpreter for arbitrary OSM restriction extensions. Unsupported applicable restriction values, missing source way members, invalid member cardinalities, and applicable conditional turn restrictions fail with a relation ID. A triggered `only_*` rule without a complete allowed exit also fails; use a complete/full graph rather than silently dropping its constraint. A `no_*` rule with no complete movement in retained geometry is reported as inactive, for example when its approach way was excluded as private.

## Car and barrier policy

Defaults: width **1.8 m**, height **1.6 m**, weight **1.5 t**. CLI options `--car-width`, `--car-height`, and `--car-weight` require positive finite decimal values. A vehicle's actual dimensions must be supplied when these defaults are inappropriate.

Permissions are evaluated from most specific to least specific: `motorcar`, `motor_vehicle`, `vehicle`, `access`. On ways, a mode's directional value is checked before that mode's non-directional value. Empty/default permissions and explicit `yes`, `permissive`, `designated`, or `official` pass. Other values are conservatively blocked for this generic through-car profile, including `destination`, `customers`, `delivery`, and `private`. Destination/customer privileges are not inferred from an endpoint or a driver's identity.

Node permissions apply even when no barrier tag exists. Locked nodes are blocked. Physical barriers such as bollards and unrecognized barrier types are blocked. Gates, lift gates, swing/sliding gates, and chains require affirmative access; an untagged gate is conservatively blocked. Entrances, toll booths, and cattle grids are passable by default unless another access/dimension/locked rule blocks them. This is an explicit model policy, not an assumption that every mapped gate is permanently closed.

`maxwidth`, `maxwidth:physical`, `maxheight`, `maxheight:physical`, and `maxweight` are checked on nodes and ways. Plain decimal values and metric `m`/`t` suffixes are supported; `none` means no limit. Unrecognized units/values are conservatively blocked and reported. Impassable ways are blocked. Motorcar/motor-vehicle/vehicle one-way overrides take precedence over generic one-way values; unsupported one-way modes such as alternating operation are blocked in car mode.

Relevant node/way conditional permissions are blocked because this profile has no departure-time evaluator. Lane-specific rules, physical barriers mapped only as intersecting lines, holiday schedules, live feeds and conditions changing during travel remain outside this version. Static closure and speed inputs are supported separately by the scenario layer; they cannot reopen a profile-blocked movement. Data omissions cannot be inferred from road geometry.

All selected geometry nodes remain available for inspection, including nodes that a car cannot use. A blocked start or destination produces no route, including a same-node query. The engine does not silently snap to a different road. Roads filtered out by the base supported-road/private-access importer are outside the routing domain; the car profile cannot add them back.

## Auditing and reproducible tests

`summary.txt` records the profile, source relation count, applied/inactive counts, physical node count, history-state count, barriers, and blocked/allowed arcs. `rules.csv` records relation IDs, statuses, and reasons; `barriers.csv` records barrier tags and node decisions; `blocked_arcs.csv` explains each excluded arc. `route_edges.csv` records the exact directed OSM segments, so node-only ambiguity at parallel roads does not hide a restriction violation.

Each returned car route is independently replayed against permissions and direct restriction-pattern matching outside the timed search. Agreement between Dijkstra and A* is also checked. Unit tests compare the production automaton search against a separate finite-history state enumeration and Bellman-Ford solver, plus explicit expected detours. The real Jaipur test uses the full 31,929-node graph and validates the pinned counts and all 100 seeded paired routes.

The pinned Jaipur data has **29 relations: 23 via-node and 6 via-way**. Of these, **28 are active**. Relation **21169525** approaches from private way **1546262037**, already excluded by the base road filter, so it is inactive. All six via-way restrictions are active. Within the retained graph there are **228 barrier-tagged nodes**, **58 blocked nodes**, and **174 blocked arcs**. The 100-query car run has **96 reachable / 4 unreachable** queries; 10 reachable routes are longer than the geometry-only profile on the same endpoints. The two algorithms agree on every result. This demonstrates enforcement on the available data, not complete coverage of all real Jaipur restrictions.
