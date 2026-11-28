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
- `opens_at` (walls, streets, plots; optional, 1..3, default 1): the town level from which the element exists, so a
  town grows in place. Read into `PlacedKit::opens_at`, `Street::opens_at`, `Plot::opens_at`.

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

## Town layout (generated towns, decision D24)

A town plan is geometry an author draws; it comes out a rectangle of straight streets. A **town layout** keeps only the
**intent** and a seeded generator makes the geometry: `grow_town(layout, site, seed)` (`core/town_layout.{hpp,cpp}`).
A new format rather than town_plan v2, because nothing in it is geometry the game reads: a layout is an input to the
generator, a town plan is what a game places. `load_plans` puts layouts in `Plans::layouts`.

```json
{ "format": "town_layout", "version": 1, "id": "core:town_grown", "styles": [], "size": [220, 220],
  "square": { "x": 110, "z": 114, "radius": 11 },
  "back": 0,
  "gates": [180, 80, 285],
  "rings": [ { "opens_at": 1, "radius": 40, "irregularity": 0.12, "wall": true, "free_plots": [8, 14] },
             { "opens_at": 2, "radius": 62, "irregularity": 0.16, "free_plots": [16, 26] },
             { "opens_at": 3, "radius": 82, "irregularity": 0.12, "wall": true, "free_plots": [35, 140] } ],
  "spill": 24,
  "walls":   { "segment": "core:wood_wall", "length": 1, "tower": "core:guard_post", "tower_every": 30,
               "thickness": 2 },
  "streets": { "kit": "core:stone_paving", "bridge": "core:stone_bridge", "main_width": 6, "lane_width": 3.5, "density": 1 },
  "plots":   { "small": [6, 7], "medium": [9, 10], "large": [14, 12], "mix": [0.7, 0.25, 0.05], "gap": 1, "setback": 0.5 },
  "baselines": [ { "id": "keep", "baseline": "keep", "size": "large", "w": 22, "d": 16, "near": "back", "opens_at": 3 },
                 { "id": "smithy", "baseline": "smithy", "size": "medium", "near": "gate", "opens_at": 1 } ] }
```

A **bearing** is degrees in the `facing` sense: 0 = -z, 90 = +x, 180 = +z, 270 = -x.

- `square`: the market square's centre and radius (the generator may move it off the water, below).
- `back`: the bearing of the town's back, where the keep goes (a site's `rise` overrides it).
- `gates`: bearings of the gates when the site brings no roads.
- `rings`: the town's growth, inner to outer, `opens_at` and `radius` (roughly, metres from the square) both growing.
  Each ring is a rough polygon whose corners are pushed in or out by up to 1.6 x `irregularity` of the radius; `wall: true` walls it; `free_plots: [min, max]` is how many
  plots without a baseline open at that level.
- `spill`: how far past the last ring houses go on along the roads.
- `walls`: `segment` (required when a ring is walled), optional `tower` and `gate` kits (no gate kit = an opening),
  the segment `length`, `tower_every` metres, the wall `thickness`.
- `streets`: optional street and bridge kits, the main street and lane widths, `density` (radials and forks; 0 = none).
- `plots`: `[frontage, depth]` per size, the free plots' size `mix`, the `gap` between plots, the `setback` from a
  street's edge.
- `baselines`: `id` (unique), `baseline` (a game's building kind; `harbour` is the generator's own), `size`, optional
  `w` / `d`, `near` -- `square`, `gate` (the main gate: the one nearest the front), `back`, or absent (nearest the
  square) -- and `opens_at`. The keep (the first `back` baseline) may carry `"yard": true`: the generator walls its
  yard (below). `yard` on any other baseline is refused (`baselines[1].yard: only the keep (a back baseline) has a yard`).

Validation names the first problem like a plan's: `plan core:town_grown: rings[1]: opens_at and radius must grow ring
by ring`, `walls.segment: unknown kit core:no_such`, `baselines[1].near: unknown near moon (square, gate or back)`, ...

### Site (`parse_site`, `kitbash::Site`)

What the world says about the place, in plan metres; every key optional:

```json
{ "roads": [180, 75], "river": { "points": [[165, 0], [176, 66], [181, 220]], "width": 12 },
  "coast": { "points": [[176, 0], [165, 110], [181, 220]], "water": 90 }, "rise": 0 }
```

`roads`: bearings roads arrive from (each gets a gate and a main street; none = the layout's `gates`). `river`: a
polyline across the plan and its width. `coast`: a shoreline polyline (edge to edge) and the bearing of the sea's side.
`rise`: the uphill bearing (the keep's side).

### Output (`GrownTown`)

The concrete data a game places, every element with `opens_at`:

- `walls` (`PlacedKit`): segments and gates are chords of the wall's curve, origin at the piece's start, local +x
  along the wall (`rotation` degrees about +Y, as in a town plan); towers centred on a joint (at the start, at turns
  over 22 degrees, beside each gate, every `tower_every` metres). Ring by ring (each ring's pieces together, in
  order). **Every ring is one closed loop, broken only by gates and the water**: the last piece is laid back so it
  ends on the ring's start (it overlaps the one before), a chord whose middle is wet is left out (so both ends of that
  break are on the water), and no ring comes within 8 m of another or crosses itself.
- `dropped_rings` (`DroppedRing`: `opens_at`, `reason`): a walled ring the generator could not close (it would leave
  the plan, or come within 8 m of a ring inside it) is left out whole -- never a fragment ending in open ground -- and
  listed here so a game can log it. JSON `"dropped_rings"`, only when there are any.
- `yard` (`PlacedKit`s like `walls`, opening with the keep) and `yard_merged`: the keep's yard wall when the keep has
  `yard: true`. The keep plot's rectangle when it stands 8 m clear inside the core wall; otherwise (`yard_merged`) its
  two sides run on from the plot's front corners back to the core wall, and the yard shares that run of the core wall.
  Towers at its corners; the front's middle piece is a gate (or an opening with no gate kit) onto the square -- the one
  gate no street crosses. Streets keep off the yard, lanes stop at it, plots stay off it. JSON
  `"yard": {"merged": bool, "walls": [...]}`, only when there is one.
- `streets` (`Street`): polylines with a width and kit; main streets (the arriving roads, opens_at = the first ring)
  first, then the wall fragments, radials, lanes, quays. A street is split where its level changes.
- `bridges`: `a -> b` where a main street crosses the river, with the bridge kit and width.
- `plots` (`GrownPlot`): centre `x, z`, `w` along the street, `d` back from it, `facing` in degrees (any angle; the
  front looks at the street), `size`, `baseline`, `opens_at`; `corners()` gives the rectangle. Baselines first (in
  layout order), then free plots `lot_N` and quay plots `harbour_N` by level and distance from the square.
- `square_x / square_z / square_r`, and `missing`: baselines that found no room.
- `town_json(town)`: the same as JSON, numbers rounded to millimetres.

### How it grows

1. The square moves straight away from water until the core ring's width of land lies between them.
2. Rings: a lopsided polygon round the square, 5-7 corners for the core and 7-9 past it at irregular angles, so a wall
   runs straight between towers and turns at the corners. Each corner is pushed or pulled (`irregularity`); every ring
   is shifted toward the front (the core by a quarter of its radius, outer rings a little further), so the square and
   the keep sit at the back of the core and the core at the back of the town; past the core one to three districts
   (bearings away from the back, toward dry land in the plan) bulge the outer rings out as lobes, so the outer ring is
   a whole district deep on one side and a thin strip on another. The core wall clears the keep; each ring stays 12 m
   outside the last. The wall's radius is pressed in to stay inside the plan and off the water (it then follows the
   bank or the plan's edge; on a coast it leaves room for a quay street); against the plan's edge a walled ring keeps
   10.5 m for each walled ring outside it. Where that pressing brings a walled ring within 9.5 m of the walled ring
   inside it (both follow the same bank), it is pushed back out -- radially, then until every sample is 9.5 m clear --
   into the water, where it ends (a push over the water stops in it: a wall never hops to the far bank); pushed onto a
   coast's quay strip it goes on into the sea, so it ends on the shore and the quay stays. Then each walled ring's
   chords are walked and checked; one that would leave the plan or come within 8 m of a kept ring is dropped whole.
3. The keep (the first `back` baseline) fronts the square at the back, near the core's back wall.
4. Main streets: from the square toward the plan's edge on each gate's bearing, 4 m steps that turn toward the target
   while a slow random wobble bends them; they steer round the keep and the sea, and cross a river square to its banks
   (a bridge). A gate behind the keep leaves the square beside it.
5. Street fragments along each wall, never a full ring: arcs of 45-100 degrees inside each wall (a plot row between
   them and the wall) and longer ones outside the core's wall; radials from the one outside the core out to the next
   wall; forks at irregular angles off the main streets, radials and fragments, then forks off those forks. A lane
   wobbles until it meets a street (and joins it), a wall, water, the square, the keep or the edge, or ends where it
   is (a dead end).
6. On a coast, a quay street along the shore; the plots on its water side are `harbour` plots.
7. Street levels: a ring street opens with its ring; any other piece with the ring it runs in, never before the piece
   it grows from.
8. Baselines, each at the best free spot along any street by its `near` (with a little seeded jitter): first within its
   level, else a later ring's (it then opens with that ring), else along a road outside; failing all, `missing`.
9. Free plots: every street is walked on both sides, a size drawn from the mix (frontage x0.85-1.15, depth x0.8-1.35,
   so blocks are of uneven depth; where it does not fit a small plot, then a shallow small one), a rectangle set back from the street
   and turned to face it, kept when it overlaps no plot (with `gap`), street, wall, water or the square and stays in
   the plan (outside the last ring only along main streets and quays, within `spill`). A plot never opens before its
   street.
10. Each level keeps at most `free_max` free plots, its own nearest the square first; the rest move to the next level
    (the town fills in as it grows); what the last level cannot take is dropped.

### Determinism

The same (layout, site, seed) gives the same bytes on every platform: the PRNG is splitmix64 seeded with
`plan_hash("<layout id>#<seed>")`; sin, cos and atan2 are the generator's own, from `+ - * /` (libm's differ in the
last bit between platforms); `sqrt`/`floor` are exact; containers are vectors walked in order; and
`core/town_layout.cpp` compiles with `-ffp-contract=off` (an FMA changes the last bit: an arm64 build with
`-ffp-contract=fast` grows a different town, an x86_64 build without it the same bytes as arm64). **A game that
compiles `core/*.cpp` in its own target must pass that flag for this file.** `tests/town_layout_tests.cpp` pins the
hash of seed 42's town; re-pin it only for a deliberate change to the generator (last: 2026-11-27, closed rings).

The checks (`tests/town_layout_tests.cpp`, five sites x six seeds): same inputs, same bytes; six seeds, six towns; no
plot overlaps another plot, a street, a wall piece or the water; every plot fronts a street already open at its level
(or the square); each level's free plots fall in the layout's range; every baseline placed; a river site gets a
bridge that starts and ends on dry land and spans the river; a coast site gets harbour plots on the water side of their
quay, facing away from the sea. The wall rule, over the five sites plus a wide-river citadel site (a game's) x 40 seeds,
on core's layout and on an all-walled citadel (8 m pieces, 3 m thick, a gate kit): every ring closed but at gates (a
main street through each) and water, in the plan, never on the far bank, no self or ring crossings, rings >= 8 m
apart; with `yard: true` the yard is whole with one gate, closed 8 m inside or both ends on the core wall, crossing no
ring or street, no plot on it. Planted defects red: a partial arc, a gate on plain wall, a yard piece gone. A cramped
citadel drops rings whole.

`data/examples/tapestry_town/plans/town_human.json` is the same layout with Tapestry's town wall, tower and gate kits
(load it with Tapestry's kit dir). Shots: `docs/app.md`.
