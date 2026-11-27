# Town and room plans

A **town plan** says where a settlement's walls, streets and building plots go; a **room plan** says where a room's
furniture goes and where its people sit, stand, serve and sleep (anchors). Both are data: one JSON per file in
`<data dir>/plans/`, overriding by id like every kind. Code: `core/plans.{hpp,cpp}`. Fixtures: `data/core/plans/`.

Plan space is metres: `x` across, `z` deep, the plan covers `[0, w] x [0, d]` (`size: [w, d]`). A `rotation` is
degrees about +Y. A `facing` is one of `0, 90, 180, 270` (0 = the front looks toward -z, 90 = +x, 180 = +z,
270 = -x); it defaults to 0.

## Town plan

```json
{ "format": "town_plan", "version": 1, "id": "core:hamlet_crossroads", "level": 1, "styles": [],
  "size": [40, 40],
  "walls":   [ { "kit": "core:palisade", "x": 0, "z": 0, "rotation": 0 } ],
  "streets": [ { "kit": "core:dirt_road_edge", "points": [[0, 20], [40, 20]], "width": 4 },
               { "points": [[20, 0], [20, 40]], "width": 3 } ],
  "plots":   [ { "id": "inn", "x": 4, "z": 4, "w": 12, "d": 12, "facing": 180, "size": "large", "baseline": "tavern" },
               { "id": "cottage_a", "x": 4, "z": 24, "w": 6, "d": 6, "size": "small" } ] }
```

- `level`: 1, 2 or 3 (hamlet, town, city -- the game decides what a level means).
- `styles`: the style packs (`docs/style-packs.md`) the plan suits; empty or absent = any.
- `walls`: kits placed at a point (`kit`, `x`, `z`, optional `rotation`).
- `streets`: a polyline of at least two `[x, z]` points and a positive `width`; `kit` (a road kit) is optional.
- `plots`: `id` (unique in the plan), the rectangle `[x, x + w] x [z, z + d]`, `facing`, `size` (`small`, `medium`,
  `large`) and an optional `baseline` -- the building kind the plot is meant for (`tavern`, `smithy`, ...: a game's
  vocabulary; a plot without one takes whatever the game puts there).

## Room plan

```json
{ "format": "room_plan", "version": 1, "id": "core:tavern_common_room", "building": "tavern", "styles": [],
  "size": [10, 8],
  "pieces":  [ { "kit": "core:counter", "x": 2, "z": 1, "rotation": 0 }, { "kit": "core:bench", "x": 6, "z": 4 } ],
  "anchors": [ { "id": "keeper", "x": 2, "z": 0.5, "kind": "counter", "facing": 180 },
               { "id": "seat_1", "x": 5.5, "z": 4, "kind": "seat", "facing": 180 } ] }
```

- `building`: the building kind the room belongs to (matches a plot's `baseline`).
- `pieces`: kits placed like walls.
- `anchors`: `id` (unique in the room), a point, `kind` (`seat`, `stand`, `counter`, `bed`) and `facing`.

## Validation

`parse_town_plan` / `parse_room_plan` (and `load_plans`, which runs them over `catalog.plans` and lists each refused
plan in `Plans::errors`) check, and name the first problem:

| rule | error |
|---|---|
| format, version | `plan t:town: format: must be town_plan` / `version: must be 1` |
| level | `plan t:town: level: must be 1, 2 or 3` |
| size | `plan t:town: size: must be [w, d], two positive numbers (metres)` |
| a referenced kit exists | `plan t:town: walls[0].kit: unknown kit core:no_such` (walls, streets, pieces) |
| inside the bounds | `plan t:town: plots[1] (b): (21, 4) is outside the plan's [0, 20] x [0, 10]` (walls, street points, both plot corners, pieces, anchors) |
| plots do not overlap (sharing an edge is fine) | `plan t:town: plots[1] (b): overlaps plots[0] (a)` |
| known size / kind | `plots[1] (b).size: unknown size huge (small, medium or large)`, `anchors[1] (c).kind: unknown kind dance (...)` |
| facing | `plots[1].facing: must be 0, 90, 180 or 270` |
| unique ids | `plots[1].id: duplicate id a (also plots[0])` (plots, anchors) |

Plans name styles but do not check them against the catalog: a plan may suit a pack another mod ships.

## Queries

- `plots_by_size(plan, "small")` -- the plan's plots of that size, in plan order.
- `anchors(room, "seat")` -- the room's anchors of that kind, in plan order.
- `pick_plan(towns, level, style, seed)` / `pick_plan(rooms, building, style, seed)` -- one plan of that level (or
  building) that suits `style` (an empty `style` matches every plan), or nullptr.

The pick is **deterministic on every platform**: each candidate scores `plan_hash("<id>#<seed>")` -- 64-bit FNV-1a
over those bytes with a murmur3 `fmix64` finaliser (no `std::hash`, whose values differ between standard libraries)
-- and the highest score wins (rendezvous hashing; a tie goes to the smaller id). So the input order never matters,
and adding a plan only takes over the seeds it now wins; every other town keeps its plan. `tests/plans_tests.cpp`
pins `plan_hash("a")` and the seed-42 level-1 pick, both checked against an independent Python computation.

A game seeds with something stable per settlement (its id, its world cell): `pick_plan(towns, 1, styles[race],
settlement_seed)`, then fills `plots_by_size(plan, ...)` with buildings, and each building's interior with
`pick_plan(rooms, plot.baseline, styles[race], plot_seed)`.
