# Kitbash format

> **Adapted from senchara/Duskwind's `docs/modding/kitbash.md` (same author).** The kit, piece and kit-material
> format below is the library's format unchanged. What differs here: paths -- senchara's `game/data/mods/<mod>/data/...`
> is a data dir here (`data/core/kits`, `data/core/kit_pieces`, `data/core/kit_materials`); the build tool is
> `kitbash build` (see "Building"); the editor (KitEdit, the Duskwind Editor), particles, live reload, the in-game
> runtime ("At runtime", structures, `connections` consumers) and recipe rendering are senchara's and are not part of
> this library yet -- a kit material's `recipe` is validated and kept, never rendered. Sections naming senchara
> structures, buildings and tests describe where the data came from.


Build wall, prop and structure models from data: a kit file lists primitives and generators, kit materials give them
procedural textures, and a headless build writes the result into your mod as a GLB and PNGs. Status: S1a (`core:wood_wall`, drawn in the colony as
the straight wood wall; `core:lamp_post` drawn as the `crystal_lamp` structure, `core:torch` as the `torch` and
`core:bench` as the two-cell `bench`, 2026-10-21; `core:wood_chair` as the `wood_chair`, 2026-10-22; `core:red_bed`,
`core:dining_table` and `core:stove` as the `bed`, `dining_table` and `stove`, and `core:solar_array` and `core:research_desk`
(each with an unlit `off` output for `visual_unpowered`), rebuilt from their Tripo models, 2026-10-23; the modular `core:stone_bridge` and `core:wood_bridge` are built models not yet placed by
any structure; bridge placement is S1d; for the showcase village, 2026-10-23: the `core:fence` template and its
`core:wood_fence` instance as `wood_fence` and `wood_gate`, `core:plaster_wall` as `plaster_wall` and `plaster_door`,
and the `core:wood_floor` and `core:tile_floor` slabs as `wood_floor` and `tile_floor`; 2026-10-31: the last Tripo and
loose models -- biolab, fabricator, supply depot, campfire, butcher spot, wood pillar, realm beacon, sculpture, sleeping
spot, crystal floor -- so every structure and building now draws a kit model, see "Rebuilds of Tripo models"). A kit drawn by a structure is authored inside its footprint
(`[0,width] × [0,depth]`, like any structure model): the bench's parts sit at x 0.28..1.72, z 0.5; a 1x1 prop
(torch, lamp post) stands at x = z = 0.5, its cell's centre (a kit centred on the origin draws on the cell's
CORNER). A kit material with `emission` glows (`core:crystal` 0.6; below).

## What a kit is

A kit is one JSON file in `<mod>/data/kits/` (`*.kit.json`; one kit per file). It lists parts (a primitive or a
generator, each with a kit material), optional variants, and the GLB each variant builds to. The `kits` catalog is
`Content.kits` (`get(id)`, `all()`); a later mod overrides a kit by id. An invalid kit is logged
(`[Content] dropped kit '<id>': <path>: <message>`) and dropped. A `kits` filter named `kit_types` can edit the set.
At game start only the **structural** checks run (fields, parts, variants, outputs, sockets, particles): the
**geometry** checks below (a generator that fails, the triangle budget) build every output's mesh, so they run where the
GLB is written -- `KitBash.validate(kit)`, the editor's kit document and `bin/kit-build.sh` -- not on every boot
(they cost ~4.5 s of a new game's load for core's kits; docs/performance/2026-11-08-load-time). The game draws the
GLB, so build your kit before you ship it. ⚠ OWNER DID NOT RULE.

## Kit file

```json
{ "format": "kit", "version": 1, "id": "core:wood_wall",
  "parts": [ { "id": "wall", "generator": "core:plank_wall", "params": { "planks": 6 }, "material": "core:oak_plank",
               "at": [0, 0, 0], "rot": [0, 0, 0] } ],
  "variants": { "tall": { "set": { "wall.params.height": 3 } } },
  "outputs": { "base": "assets/kit/wood_wall.glb", "tall": "assets/kit/wood_wall_tall.glb" } }
```

- `id`: `mod:name`. `format` is `"kit"`, `version` is 1. Unknown fields are errors.
- A part has an `id` (unique in the kit), exactly one of `primitive`, `generator` or `piece` (see "Pieces"),
  `params` (checked against that primitive's, generator's or piece's schema), a `material` (a kit material id;
  optional on a `piece` part), and optional `at` (metres) and `rot` (degrees, Euler YXZ).
- Frame: primitives are centred on X/Z and stand on y=0; generators run along +X from x=0, centred on z=0. A
  generator's sub-parts are placed in the generator's own frame, then moved by the part's `at`/`rot`.
- `variants`: each has `remove` (part ids), `add` (parts) and `set` (a map from `"<part id>.<path>"` to a value, e.g.
  `"wall.params.height": 3`). Order: remove, add, set. `base` is the kit without a variant.
- `outputs`: `base` and/or a variant name, each a mod-relative `.glb` path (no `..`, `:`, `\`, or leading `/`). A
  name that is not `base` must be a variant.
- `modular` (optional): which outputs make a variable-length run; see "Modular kits".
- `sockets` (optional): the kit's own attachment points, written and checked exactly like a piece's (see "Pieces").
- `particles` (optional): particle effects the kit's model carries wherever it is used; see "Particles".
- `category` (optional, a non-empty string; an instance may carry one too): the group the editor's Kits tab lists
  the kit under. A kit without one is listed under `Other`, after every named group. Core uses `Furniture`,
  `Lighting`, `Workstations`, `Power & Arcane`, `Props`, `Walls & Doors`, `Fences`, `Bridges`, `Floors & Paths`,
  `Buildings`, `Settlement`, `Nature` and `Vehicles`; a mod may use these or name its own. `KitBash.categories()`
  returns `{ { name, ids } }` (names sorted, `Other` last; ids sorted), and the `kit.describe` editor command returns
  the same list as `kits` (plus the file's `category` in `document` when given a file).

## Modular kits

A kit that repeats along +X (a fence, a wall, a bridge) declares an optional `modular` block naming which outputs make
a run:

```json
"modular": { "start": "start", "middle": "middle", "end": "end", "step": 4, "start_length": 4, "end_length": 4 }
```

- `middle` (required): the output repeated N times (N >= 0); `step` (required, > 0): the metres one middle occupies.
- `start`, `end` (optional): the outputs that open and close the run; each needs its length (`start_length`,
  `end_length`, > 0), and a length without its piece is an error.
- Every named piece must be a key of `outputs` (it needs a built GLB). Each piece is modelled in its own frame with
  its x = 0 at the joint with the piece before it, running along +X.
- Errors are positioned: `modular.middle: required`, `modular.start: no output <name>`, `modular.step: expected a
  length > 0`, `modular.<field>: unknown field`.

`KitBash.modular_run(kit, n)` returns the run with `n` middles as `{ { variant, offset } }` in order, plus its total
length: piece `i` goes at `offset` metres along +X. `core:stone_bridge` with 2 middles is
`start@0, middle@4, middle@8, end@12`, 16 m. A placement that builds a run (S1d) and the Kitbash editor's preview
both use it, so any modular kit a mod ships gets both.

`core:stone_bridge` is the worked example: `middle` is one 4 m arched section (`core:arch_wall` spandrels, a
`core:arch_ring`, deck, parapets and a pilaster pair over the crown); `start` is a 4 m ramp and landing with lamp
pillars; `end` is `start` mirrored. Joints between pieces fall on plain wall, so nothing overlaps across a joint and
the 2 m ashlar texture lines up (every offset is a multiple of 2 m). Since the 2026-11-19 model pass (B8) its walls,
spandrels and ramps are `core:sandstone_ashlar`, the deck, landing and a ramp slab `core:flagstone_painted` (no
bevel: it meets the next piece flush), the parapets are inlined wall + coping boxes (`parapet_l`,
`parapet_l_coping`, ...) with two brass-capped posts each a middle, and the landing pillars (`corner_l` / `corner_r`)
carry a big brass lantern with crystal panes. 1264 / 1162 / 1264 triangles.

`core:wood_bridge` is the cheap one, for a colony without stone or crystal: a flat 2 m `step` (start, middle and end
are each 2 m) of six wide `core:plank_slat` boards (`core:workshop_oak`) laid across two barked log beams
(`core:cylinder`, `core:painted_bark`, at the deck edges), rope sides (`core:rope` cylinders at 0.72 m and 1.1 m) on a
rope-wrapped post every middle, and a heavy capped, rope-wrapped post pair (`core:pyramid_cap`, `core:oak_painted`) at
each end instead of a ramp, where the beams show their sawn ends. Every piece stands on y = 0, spans x 0..2 and is
centred on z = 0 (the deck is 2 m wide, the end posts' rope wraps reach z ±1.19), the same frame as
`core:stone_bridge`, so one S1d placement rule serves both. Its deck top is 0.31 m in every piece. 1008 / 632 / 1008
triangles (model pass B8, 2026-11-19).

### A bridge per cell (`core:plank_bridge`)

The modular run above is for the editor. A placed bridge (`wood_bridge`) draws one **1 m piece per cell** instead,
inside the cell's own [0,1] frame and running along +X, so the ordinary 1x1 connections pick each cell's piece. The
template `core/data/kits/plank_bridge.kit.json` is a deck of four `core:plank_slat` planks (top at y 0.06, actors walk
at y 0) on two square edge beams (`stringer_n` / `stringer_s`, unbevelled: they meet the next cell flush), a railing
each side (a post at mid-cell, a chunky top rail and a mid rail the cell's length) and, under it, a trestle bent at
mid-cell: a pair of square piles each side (`pile_n` / `pile_n_b`, `pile_s` / `pile_s_b`, x 0.34 and 0.66) from the
beams down to `-support_depth`, one cap block across, and an X brace on each outer face (`brace_n_a/_b`,
`brace_s_a/_b`). Variants: `middle` (the base), `end` (heavy capped and collared posts on the west edge: the cell
joined only to the east) and `isolated` (capped posts at both edges). Its `connections` table (family `bridge`, ports 10 = east + west) maps mask 2
to `end`, 8 to `end` turned 2, 10 to `middle`, 0 to `isolated`, and the rotation-1 masks (1, 4, 5) to the same pieces
turned; the masks a two-port piece cannot reach draw `middle`.

| param | default | meaning |
|---|---|---|
| `deck` / `frame` / `brace` | `core:workshop_oak` / `core:oak_beam` / `core:oak_painted` | kit materials of the planks / everything else / the X braces |
| `support_depth` | 1.35 | metres the piles reach below the deck: the deepest bed the instance serves |
| `brace_drop` | 0.45 | vertical extent of each X brace, from 0.25 m under the deck |
| `brace_angle` | 54.58 | degrees from horizontal, `atan(brace_drop / 0.32)` (a side's two piles are 0.32 m apart along X) |
| `brace_length` | 0.5522 | `sqrt(0.1024 + brace_drop^2)` |

The brace's angle and length are params because the expression grammar is linear: an instance states them for its
`brace_drop`. Instances (one per depth tier, named by the def's `connections.depth_kits`): `core:wood_bridge_shallow`
(`support_depth` 0.55, beds to 0.55 m: a shallow ford's is 0.35; `brace_drop` 0.25), `core:wood_bridge_mid` (1.35: a
default 0.8 m shore plus its 0.35 floor; 0.45) and `core:wood_bridge_deep` (3.8: the deepest body, 2.7 + 1; 0.6). Each
outputs `assets/kit/wood_bridge_<tier>_{middle,end,isolated}.glb` (444 / 636 / 828 triangles since the 2026-11-19
model pass, B8; 684 / 792 / 900 before). A piece's piles may reach below
the bed; the river floor hides the rest. Rebuild them with `./bin/kit-build.sh core/data/kits/plank_bridge.kit.json`.
**Side by side (2026-11-06, the 2-wide dock).** Like `core:stone_span` below, every mask entry names `"sides"`
(`<v>_n` / `<v>_s` / `<v>_ns`): the joined side drops its rail post, top and mid rail and its end posts, and its planks
run to the cell edge (0.96 m planks become 0.98, or 1.0 with both sides joined), so a 2-wide dock or two parallel
wooden bridges read as one deck railed on the outer sides only. Each tier outputs the nine side models too
(`middle_n` 376, `middle_ns` 308 triangles). Gate: `core/tests/structures/dock_side_joins.test.lua` (it reads the
planks by the `deck` material, so the braces wear their own `brace` material).
A sturdier or stone bridge is another instance (other materials) or another template with the same connections table.

**The stone bridge (`core:stone_span`, 2026-10-27)** is that second template: the same 1 m frame along +X, the same
16-mask `connections` table (mask 0 `isolated`, 2/8/4/1 `end` turned 0/2/1/3, 10/5 `middle` turned 0/1). Each cell is
a `core:sandstone_dressed` deck (top y 0.06) **1.7 m wide** (it overhangs the cell 0.35 m each side over the water,
so a one-cell line reads as a road bridge) with a `core:parapet`-style wall and coping each side. **One arch spans the
whole bridge.** A cell sees only its four neighbours, never the span's length, so the arch lives in the `end` piece:
a `core:arch_wall` spandrel `$span` m long with a `core:arch_ring` (springing at `spring_y`, `rise` high) reaching
from that end's bank edge across the river, built on **half** the deck's width (z 0.5..1.36). The far end is the same
piece turned 2, so its copy covers the other half: the two halves meet on the centre plane and read as one full-width
arch with no doubled faces. `middle` cells are deck and parapets only; `end` also adds a bank abutment and a pair of
`core:stone_pillar` newels on its free edge; `isolated` has abutments at both edges and no arch. Params:
`support_depth` (default 3.8: the deepest bed), `spring_y` (-1.3: set it near the water line), `span` (6: **the
bridge's length in cells**) and `rise` (0.85: at most `(span - 0.4) / 2`, below the deck). ⚠ A bridge of another
length still draws both half-arches, `span` m from each bank: they overlap (shorter) or leave a flat deck at the crown
(longer), so give each bridge length its own instance (`span` 4, 8, ...) and def. The instance `core:stone_bridge_span`
(`span` 6) outputs `assets/kit/stone_bridge_span_{middle,end,isolated}.glb` (232 / 1468 / 980 triangles since the
2026-11-19 model pass, B8: a 6-cell bridge is 3864) at `spring_y` -1.55 and `rise` 1.15 (2026-10-27 round 3: the feet just above a depth-1.6 body's water,
the crown just under the deck, the tallest arch that water allows; the template defaults stay -1.3 / 0.85) and is the `stone_bridge` def's `connections.kit` (4 stone a cell). Unlike `core:stone_bridge` (the 4 m editor run above), it draws per cell, so a
dragged or layout line of any length is one bridge.

**Side by side (2026-11-03, the 3-wide ancient road).** Every mask entry of `core:stone_span` also names `"sides": {
"1": "<v>_n", "4": "<v>_s", "5": "<v>_ns" }`: the variant drawn when other lanes stand beside the piece (keys are the
open sides in the piece's OWN frame, 1 north / 4 south; see structure-visuals.md "Side joins"). `middle_n`, `end_s`,
`isolated_ns`, ... drop that side's parapet, coping, string course and newels and stop the deck (and abutments) at
the cell edge there, so three lanes read as one 3 m bridge railed on its outer two sides. An instance that does not
list a side output simply keeps that side railed. Material params (`deck_material`, `block_material`,
`dressed_material`; defaults since the model pass (B8, 2026-11-19): `core:flagstone_painted` deck stones (a 2x2-slab tile read as a checkerboard in game),
`core:sandstone_ashlar` walls, `core:sandstone_dressed` coping, string courses and the 0.3 m arch ring) and the newel
choice (`carved_newels`: a dressed shaft on an ashlar plinth with sunk panels, a collar and a `core:brass_painted`
pyramid cap and finial; `plain_newels`: a block and slab cap in the kit materials) let an instance re-skin it.
Each side's coping is two blocks (`coping_n`, `coping_n_1`), so a cell reads as coping stones.
`core:ancient_bridge_span` (the `ancient_bridge` def, the world's roads over water) is the same span in
`core:flagstone` / `core:mossy_ashlar` / `core:kerb_stone` with plain newels, outputs
`assets/kit/ancient_bridge_span_*.glb` (232 / 1212 / 468 triangles). ⚠ The deck has **no bevel**: each cell is its own model, so a chamfered
deck top stopped 2 cm short of every cell edge and drew a dark line along and across the bridge (owner 2026-11-04;
gate `core/tests/kitbash/kit_stone_span.test.lua`). Any per-cell part that meets its neighbour flush must not bevel.
Likewise a `core:cells` material that tiles across cells wants `jitter` below 1 (`core:flagstone` uses 0.6): at 1 two
seeds can fall almost together and leave sliver stones that fan from one point, repeated in every cell.

## Primitives and generators

A primitive is a solid built from faces. Every built-in stands on y=0 and is centred on X and Z. All take `wobble`
(number, 0..0.1, default 0): hand-made unevenness in metres. Vertices move by a hash of their position, so corners
shared by two parts move together and leave no crack, but only when both parts use the same `wobble`; give touching
parts the same value, and keep it small relative to the part (a wobble near half the part's size folds it). Surfaces are grouped by material; a face that is flat, opposite
and fully covered by another part's flat face is dropped (parts 1 mm apart keep theirs).

| id | params | shape |
|---|---|---|
| `core:box` | `size` vec3 (width, height, depth, min 0.001); `bevel` number 0..0.5, default 0; `smooth` bool, default false | A box. `bevel` chamfers every edge, clamped below half the smallest side. 12 triangles, 44 with a bevel. `smooth` pillows the shading: each corner's normal leans toward that corner by (offset / half size)², the same on every face that shares it, so a bevelled box reads as a worn stone or a cast bar instead of a hard-edged crate. |
| `core:wedge` | `size` vec3 | A ramp: full height at -Z falling to 0 at +Z. 8 triangles. |
| `core:cylinder` | `radius` number (min 0.001); `height` number (min 0.001); `sides` int 3..32, default 8; `top_radius` number, default -1 (any negative value means `radius`); `smooth` bool, default false | An upright prism with flat caps. 8 sides is 28 triangles. A `top_radius` other than `radius` tapers or flares it; 0 closes it to a point (a pyramid with 4 sides, `sides + sides - 2` triangles). `smooth`: the sides shade round (each corner takes the cone's own normal; the caps stay flat), so 12-16 sides read as a log or a bottle instead of a faceted prism, at no triangle cost. |
| `core:lathe` (2026-11-19) | `profile` list of 2..48 `[radius, y]` (bottom to top, min 0); `sides` int 3..32, default 12; `squash` 0.1..1, default 1 (the depth, Z, scale: an oval section); `smooth` bool, default **true** | A turned solid: the profile revolved round Y. Each segment is a ring of quads (a triangle where a radius is 0); an end with a radius above 0 gets a flat cap. Balusters, urns, candlesticks, column shafts with entasis and base/capital mouldings, domes, a robed figure (`squash` 0.7), feathers (`squash` 0.3). `smooth` averages a point's two segment normals unless they meet sharper than ~50 degrees, so a moulding's crease stays crisp. A sphere's profile: `[r sin(pi i/n), r - r cos(pi i/n)]` for i = 0..n. Frontier's dungeon statue, throne, altar and columns use it (docs/art/2026-11-19-dungeon-awe/round3/gen_r3_kits.py). |

UVs are box-projected from the pre-wobble positions at the material's texel density (default 256 px/m on a 512 px
layer), so a texture does not swim when `wobble` changes. ⚠ **A floor material must repeat once per 1 m cell:** give it
`texel_density` 512 (the whole 512 px layer per metre). At 256 a 1 m floor cell samples only half of a 2 m texture,
its edges never meet the neighbour's, and the cell grid reads through a paved area (showcase CP3, 2026-10-23).

### Generators

A generator expands to a list of parts (primitives or other generators) from its params. Built-ins:

| id | params | result |
|---|---|---|
| `core:plank_wall` | `length` (1), `height` (2.1), `thickness` (0.16), `planks` int 1..64 (6), `gap` 0..0.1 (0.012), `bevel` 0..0.1 (0.008), `wobble` | `planks` horizontal boxes stacked from y=0 with `gap` between them. |
| `core:post_frame` | `length` (1), `height` (2.5), `rail` (0.2), `thickness` (0.22), `posts` none/start/end/both (none), `post_width` (0.22), `bevel` 0..0.1 (0.02), `wobble` | A bottom and top rail plus the chosen posts: 2 to 4 boxes. |
| `core:arch_ring` | `span` (3, min 0.1), `rise` (1.5, at most `span / 2`), `depth` (2.5), `thickness` (0.35, min 0.02), `blocks` int 1..64 (11), `bevel` (0.02), `wobble` | The voussoirs of an arch: `blocks` boxes round a circular segment from (0, 0) to (`span`, 0) whose middle is `rise` high (`rise = span / 2` is a semicircle). Each block is `thickness` deep radially, `depth` along Z, and as wide as the arc's chord at the outer radius, so neighbours meet at the extrados. |
| `core:arch_wall` | `length` (4), `height` (2), `span`, `rise`, `depth` (as `core:arch_ring`), `column` 0.02..2 (0.2), `clearance` 0..0.5 (0.1), `bevel` (0), `wobble` | A solid wall with an arch-shaped opening `span` wide centred in it: a pier box each side plus one strip per `column` of span, each stopping `clearance` above the intrados. Pair it with a `core:arch_ring` of the same `span`/`rise` at x = (`length` - `span`) / 2, a little deeper than the wall so the ring stands proud and covers the strips' stepped bottoms. |
| `core:post_lantern` | `column` (1.45, min 0.05) | `core:lamp_post`'s brass and crystal lantern on a dark iron column `column` tall (13 parts). A point prop: centred on X/Z like a primitive. Its sub-parts name their own materials. |

A generator that is not given a valid shape (an arch `rise` over half its `span`, an opening wider or taller than its
wall) fails with a message. Lengths are in metres (minimum 0.05; `thickness`, `rail` and `post_width` minimum 0.01). A generator's `wobble` is
0..0.05, default 0, passed to every box. A generator may nest another generator (or a piece) up to depth 4. A generator that throws is reported as
`generator <id> failed: <error>` at its part. A kit over `KitBash.TRIANGLE_BUDGET` (4000) triangles in any output is an
error naming the count. Both are geometry checks: `KitBash.validate` and `bin/kit-build.sh` report them; a game boot does not.

## Registering your own

Ids are `mod:name`. Registering is the whole mechanism: the built-ins use the same calls, and a total conversion may
`KitBash.unregister(id)` any of them.

```lua
KitBash.register_primitive('mymod:slab', {
    params = { size = { type = 'vec3', min = 0.001 } },           -- a KitSchema schema
    build = function(p, emit)                                       -- p: params with defaults filled in
        -- emit:face(points, flat): points are { x, y, z } tables, counter-clockwise seen from OUTSIDE.
        -- emit:face(points, flat, normals): optional normals, one unit { x, y, z } per point, shade the face round.
        -- flat = true lets the face be dropped when another part's flat face exactly covers it from the other side.
    end })
KitBash.register_generator('mymod:fence', {
    params = { length = { type = 'number', min = 0.1, default = 1 } },
    expand = function(p)                                            -- returns a list of parts, same shape as a kit's
        return { { primitive = 'core:box', params = { size = { p.length, 1, 0.1 } }, at = { p.length / 2, 0, 0 } } }
    end })
```

A generator's sub-parts take their material from the generator's part when they name none. Other helpers:
`KitBash.primitive(id)`, `KitBash.generator(id)`, `KitBash.ids('primitive' | 'generator')`, `KitBash.validate(kit)`
(returns a list of `{ path, message }`), `KitBash.expand(kit, variant)`, `KitBash.mesh(kit, variant)` (its result
also carries `part_bounds`), `KitBash.part_bounds(kit, variant)` (`{ [part id] = { min = {x,y,z}, max = {x,y,z} } }`
per top-level part in kit space — a piece or generator part's box covers all it expands to; taken from every emitted
face, hidden ones included, at pre-wobble positions; nil + errors for an invalid kit),
`KitBash.check_part(part, path, errors, ids, inherit)` (one part's checks; `inherit` lets it omit `material`).

A new kind of part is registered by the field that names it: `KitBash.register_part_kind(field, def)`, where
`def.check(part, path, errors)` validates a part that has `field`, and `def.expand(part, path, errors)` returns its
sub-parts the way a generator does (appending to `errors` instead when it cannot). Pieces are the first registrant (`piece`, from
`KitPieces.part_kind`); `KitBash.unregister_part_kind(field)` removes one.

## Pieces

A piece is a reusable sub-assembly: a lantern head, a bench leg, a stretch of railing. It is one JSON file in
`<mod>/data/kit_pieces/` (one piece per file), Content kind `kit_pieces` (`KitPieces.get(id)`; resolved after kit
materials and before kits). A later mod overrides a piece by id, and a `kit_pieces` filter named `kit_piece_types`
can edit the set.

```json
{ "format": "kit_piece", "version": 1, "id": "core:lantern_head", "category": "Lighting", "label": "Lantern head",
  "params": { "height": { "type": "number", "min": 0.1, "default": 0.32 } },
  "parts": [ { "id": "glass", "primitive": "core:box", "params": { "size": [0.2, "$height", 0.2] },
               "material": "core:crystal" },
             { "id": "cap", "primitive": "core:box", "params": { "size": [0.34, 0.04, 0.34] }, "at": [0, 0.32, 0] } ],
  "sockets": [ { "id": "base", "at": [0, 0, 0], "facing": "-y" }, { "id": "top", "at": [0, 0.36, 0], "facing": "+y" } ] }
```

- `format` is `"kit_piece"`, `version` 1, `id` `mod:name`. `category` and `label` (optional strings) are what the
  editor's piece library groups and names it by; a piece without a `category` is listed under `Other`.
- `parts`: kit parts in the piece's own frame, checked like a kit's, except a part may omit `material`: it then
  takes the material of the kit part that uses the piece. A part may itself be a piece.
- `params` (optional): a param schema (see "Param schemas"). **Every param needs a `default`**, so a piece builds
  with no params. Any part value that is the string `"$name"` is replaced by that param's value; a `"$name"` that
  names no param is an error where it is used (`parts[1].params.size[2]: no param height`). Any other string with a
  `$` is arithmetic over number params, with the socket-expression grammar below (outside it, e.g. `"($a-$b)/2"` or
  `"2*$x"`, it is an error where it is used):
  `"height": "$height-$rail*2"`, `"at": ["1-$jamb/2", 0, 0]` (`$rail*2` is `$rail` times 2; a term's `* k` / `/ k`
  takes a number, not a param). A param picks values,
  not what a part is: `"$name"` as a part's `id`, `primitive`, `generator` or `piece` is an error. A material passed
  in through a param is checked when the kit expands (`parts[1]>1.material: unknown kit material …`).
- `sockets` (optional): attachment points in the piece's frame, `{ id, at, facing }`; `id` is unique in the piece,
  `at` is metres, and `facing` is one of `+x`, `-x`, `+y`, `-y`, `+z`, `-z`.
  **Sockets follow params:** an `at` component may be a string expression over the piece's number params —
  terms joined by `+` / `-`, each `$name` or a number, optionally `* k` or `/ k`:
  `"at": [0, "$height", 0]`, `["-$length/2", 0, 0]`, `[0, "$cap_y+$cap_height", 0]`. It resolves with the
  referencing part's params (defaults for any not given), so a taller `height` moves the `top` socket up. A bad
  expression, an unknown or non-number param, or `/ 0` is an error at the component (`sockets[1].at[2]: no number
  param nope`; a misplaced character is named by its column in the text as typed, spaces counted: `"$h  *"` →
  `expected + or - at 5`), checked against the defaults. Sockets are metadata: they never change the built mesh. A kit's own
  `sockets` have no params, so they take numbers only.
- A piece that uses itself through other pieces is an error at the part that starts the loop (`cycle: a -> b -> a`).

A kit (or another piece) uses a piece with a part naming it:

```json
{ "id": "head", "piece": "core:lantern_head", "params": { "height": 0.4 }, "material": "core:brass", "at": [0, 1.45, 0] }
```

The piece expands like a generator: its parts, with `params` substituted (defaults for any not given), are placed in
the piece's frame and then moved by the part's `at`/`rot`. A piece part that names a `material` keeps it; one that
does not takes the referencing part's `material`. The reference may omit `material` when every piece part names its
own; a part left with none is an error at the expanded part (`parts[1]>2.material: required (nothing to inherit it
from)`). Pieces and generators count together toward the nesting limit. `KitPieces.sockets(id, params?)` returns a copy of a
piece's sockets in piece space resolved for `params` (`nil` for an unknown piece); `KitEdit.part_sockets(part)` gives a
kit part's sockets in kit space (its `at`/`rot` applied, its params resolved).

An invalid piece is logged (`[Content] dropped kit_piece '<id>': <path>: <message>`) and dropped, and so is any piece
that uses a dropped one; malformed data never stops the game loading. `KitPieces.validate(def)` returns the
positioned errors. `KitPieces.categories()` returns `{ { name, ids } }`, both sorted.
`KitPieces.with_pieces(set, fn)` runs `fn` with `set` (`{ id = piece }`) as the only pieces `get` sees, for a tool
previewing an unsaved piece or a test.

Core ships the pieces its own props are built from (`core/data/kit_pieces/`): `core:wall_arm`, `core:wall_post` and
`core:wall_door` (Walls; the wall blueprint below), `core:pyramid_cap` (Trim; the
four-sided cap, material from the reference), `core:plank_slat` (Wood; material from the reference),
`core:bench_end_frame`, `core:lamp_column` (Metal), `core:lantern_head`, `core:bridge_corner_post` (Lighting),
`core:stone_pillar` and `core:parapet` (Stone), `core:fence_rails` and `core:fence_gate` (Fences; the fence blueprint
below). `core:bench`, `core:wood_chair` (`core:plank_slat`), `core:lamp_post` and
`core:stone_bridge` use them (`core:wood_bridge` uses `core:plank_slat` and `core:pyramid_cap`), so overriding a
piece by id restyles every prop that uses it.

## Nodes

A part may carry **`"node": "<name>"`** (letters, digits, `_`): that part and everything it expands to (a piece's
sub-parts, a generator's boxes) is built into a **separate mesh node of that name**, pivoted at the part's origin in kit
space, so a runtime can turn it about that point. Everything else stays in the base `kit` mesh. A face is only hidden
by a face of the same node (a leaf's edge against its jamb shows once it swings). `KitBash.mesh` answers each surface's
`node` and `nodes = { <name> = { pivot = { x, y, z } } }`; `bin/kit-build.sh` writes a `MeshInstance3D` named `<name>`
at the pivot with its vertices relative to it. Core's use: the `core:door_leaf` piece (hinge at x = 0), placed by
`core:wall_door` with `"node": "door_leaf"`, and the `core:fence_gate_leaf` piece placed by `core:fence_gate`; the
renderer swings it ([doors.md](doors.md#the-model-a-swinging-leaf)).
A bad name is `parts[i].node: must be a node name (letters, digits, _)`. Gated by `core/tests/kitbash/kit_nodes.test.lua`.

## Kit templates

A **template** is a kit with a `params` schema (the piece param schema: every param has a `default`). Its parts and
variants use `"$name"` (or the arithmetic above) anywhere a piece's parts may: part params, `material`, `at`/`rot`
components, variant `add` parts and `set` values. A part in `parts` or a variant's `add` may carry
`"if": "$<bool param>"`: when that param is false the part is dropped, and the key is always stripped, so a param left
at its default builds exactly what the template built without the part (`parts[1].if: expected a bool param` when it
names anything else). A template needs no `outputs`: it builds nothing itself, and
validates by building every variant on its defaults. An **instance** is a small file that names a template:

```json
{ "format": "kit", "version": 1, "id": "core:wood_wall", "template": "core:wall",
  "params": { "frame": "core:oak_beam", "panel": "core:oak_plank", "door_leaf": "core:oak_plank", "hardware": "core:dark_iron" },
  "outputs": { "straight": "assets/kit/wood_wall_straight.glb", "door": "assets/kit/wood_wall_door.glb" } }
```

An instance has `format`, `version`, `id`, `template`, `params` and `outputs` only: no parts or variants of its own.
It resolves to an ordinary kit (the template's parts and variants with its params substituted, defaults for any not
given; its own id and outputs), which validates, builds, previews and draws exactly as one (`KitTemplates.resolve(kit)`
returns it; `KitBash.parts_for` / `expand` / `mesh` / `validate` resolve on their own). Positioned errors:
`template: no kit core:nope`, `template: core:x is itself an instance` (one level only), `template: core:x is not a
template (it has no params)`, `params.zz: unknown parameter`, a type error per the schema (`params.height: expected a
number`), `outputs.nope: no variant nope in template core:wall`, and an error inside the expanded template names it:
`parts[2]>1.material: unknown kit material core:nope (in template core:wall)`. A template part whose `id`,
`primitive`, `generator` or `piece` is a `$param` is refused. Kits resolve instances after every other kit, so an
instance of a dropped template is dropped too. `bin/kit-build.sh <instance>.kit.json` builds its outputs into the
instance's mod.

**Building a template rebuilds its instances.** A template writes nothing of its own, but building it (`bin/kit-build.sh
<template>.kit.json`, or Save in the editor) finds every enabled mod's `data/kits/*.json` whose `template` is that id
(`KitTemplates.instance_files(id)`, the FILES — an instance that failed validation at boot still reports) and builds
each one's outputs into ITS OWN mod, resolved against the template being built (the file in hand, not the copy loaded
at boot: `KitTemplates.build_instances`). Core's own instances are rebuilt too when the template is core's. Each
instance's lines carry its file: `core/data/kits/wood_wall.kit.json: built assets/kit/wood_wall_straight.glb (...)`,
or `<mod>/data/kits/x.kit.json: params.height: expected a number`. A broken instance does not stop the others, but the
build exits 1. `--check` on a template still writes nothing.

**Setting an instance's params:** `KitEdit.set_instance_param(kit, key, value)` (see "Editing ops"), or edit the
instance file's `params` and run `bin/kit-build.sh` on it.

A template may carry **`connections`**: the 16-entry port-mask table a structure reads through an instance (see
[structure visuals](structure-visuals.md) "Automatic cardinal connections"): `{ "<mask>": { "variant", "rotation" } }`
for every mask `0`..`15`, each `variant` one of the template's, `rotation` a quarter turn `0`..`3`
(`connections.7: required (every mask 0..15)`, `connections.0.variant: no variant gone`).

### The wall blueprint (`core:wall`)

`core/data/kits/wall.kit.json` is the template every wall type is an instance of. Params: `frame` (posts, rails,
jambs), `panel` (the boards), `door_leaf`, `hardware` (hinges, handle) -- materials -- and `height` (3.4),
`rail` (0.2), `thickness` (0.22), `panel_thickness` (0.16), `planks` (1), `post_width` (0.28), `door_height` (2.8, max 3.0),
`mid_post` (bool, false): a `core:wall_post` at the centre of every `straight` cell, so a long run reads as panels
between posts (an `if` part), `braces` (bool, false): a pair of `core:wall_braces` knee braces under the top beam beside
every post (straight cells brace their centre post, so turn `mid_post` on with it), and (model pass B1, 2026-11-19)
`footing` (`core:quarry_stone`) and `footing_height` (0.26): the stone footing course under the sill and the post
plinths. `planks` 1 is one infill slab whose boards are the texture (`core:oak_boards`); a higher count stacks that many
horizontal board boxes (the pre-2026-11-19 look, 44 triangles a board less than the old bevelled ones).
`post_bands` (`core:dark_iron`): the material of the two bands round each post (at the footing and where the top beam
crosses). Core's `wood_wall` and `plaster_wall` set it to their frame wood, so the bands read as wooden collars (owner
2026-11-19: the black bands looked like slits under the caps); a fortified wall of your own keeps the iron. The door's
hinges and straps still use `hardware`.
⚑ Heights (owner 2026-11-15, "walls taller ... the actors clip through the door"): a colonist card is 1.92 m in the
camera plane, which reads on screen like a ~2.6 m upright figure, so the defaults are 3.4 m walls and a 2.8 m door
(were 2.5 / 2.0). A door needs `height` >= `door_height` + `rail` + 0.12 (the lintel panel), so an instance that sets a
lower `height` sets `door_height` too. Fences and gates are their own kits and stay low.
It is built from three pieces:

- `core:wall_arm`: two footing stones, a sill, the infill (`core:plank_wall`, `planks` boards) and the top beam along +X
  from the joint, `length` 0.5 (cell centre to cell edge). A `length` 1 arm from the cell's west edge is the straight wall.
- `core:wall_post`: the post over the joint where arms meet (wider than the wall, so it hides the arm ends): a stone
  plinth, the post, a cap above the top beam and two `hardware` bands (the upper one wraps the beam crossing).
- `core:wall_braces`: two 45-degree knee braces (one per face) from a post's face up to the top beam, along +X.
- `core:wall_door`: one cell of wall with a door: footing stones under the jambs, jambs, a heavy lintel, header infill,
  the top beam and the leaf (`core:door_leaf`: one board slab, iron strap hinges, a plate and handle on both faces);
  no sill.

The parts are the cross (the post and `arm_n`, `arm_e`, `arm_s`, `arm_w`, in the cell's own 0..1 frame: +X east, +Z
south). Variants: `cross`, `t` (no north arm), `corner` (east + south), `end` (east), `straight` (one cell-long run
along X), `isolated` (the run between two end posts), `door`. The `connections` table maps each mask to one of them
and a turn, meaning exactly what a structure's own `connections.variants` means.

**Offset variants (2026-11-04; replaced 2026-10-23's edge variants and the jog T).** A wall beside an enclosed room
draws pushed toward it (`StructureRenderSnapshot.WALL_SIDE`), one side per straight wall line
([structure-visuals.md](structure-visuals.md) "Walls on the cell edge"). A straight piece just slides. A corner, T or
cross cannot, because its arms along the slide would stop short or overshoot. So the template carries one variant for
each post position, 8 per shape (24 in all), in the same turn as its mask. `corner_<x><z>`, `t_<x><z>` and
`cross_<x><z>` put the post at `$thickness/2` (`n`), `0.5` (`z`) or `1-$thickness/2` (`p`) along x and along z of the
piece's own frame, with every arm running from the post to its cell edge. `zz` is the plain variant. A mask entry names
them in an `"offsets"` map (`{ "variant": "corner", "rotation": 0, "offsets": { "nn": "corner_nn", ..., "zz": "corner" } }`).
An instance that builds all eight for every corner, T and cross mask gets the offset `0.5 - thickness/2`
(`KitTemplates.edge_offset`). One that builds none keeps its walls centred, so an older instance file still loads.
Gate: `wall_edge_offset.test.lua` ("every corner / T / cross offset model ...").

**A new wall type is one instance file plus its materials.** A stone wall: add kit materials (say
`my_mod:stone_block`, `my_mod:mortar`; see "Kit materials"), then `my_mod/data/kits/stone_wall.kit.json`:

```json
{ "format": "kit", "version": 1, "id": "my_mod:stone_wall", "template": "core:wall",
  "params": { "frame": "my_mod:stone_block", "panel": "my_mod:mortar", "door_leaf": "core:oak_plank",
              "hardware": "core:dark_iron", "thickness": 0.3, "post_width": 0.36, "planks": 4 },
  "outputs": { "isolated": "assets/kit/stone_wall_isolated.glb", "end": "assets/kit/stone_wall_end.glb",
               "straight": "assets/kit/stone_wall_straight.glb", "corner": "assets/kit/stone_wall_corner.glb",
               "t": "assets/kit/stone_wall_t.glb", "cross": "assets/kit/stone_wall_cross.glb",
               "door": "assets/kit/stone_wall_door.glb" } }
```

Run `./bin/kit-build.sh my_mod/data/kits/stone_wall.kit.json`, then give the structure def
`"connections": { "family": "wall", "ports": 15, "kit": "my_mod:stone_wall" }` (and a door def a `visual` of
`mod://my_mod/assets/kit/stone_wall_door.glb`). Every mask resolves to one of your outputs, so the instance must
output every variant the table names. Structures draw the **prebuilt GLBs** in each instance's mod: overriding
`core:wall` by id changes what validates and previews, and an instance's models change only when it is rebuilt (a
mod cannot rebuild into core's folder). To restyle core's wooden wall, override `core:wood_wall` by id: the overriding
mod then owns its outputs (paths in its own mod) and builds them with `bin/kit-build.sh`.

Core's second wall type is exactly that recipe: `core/data/kits/plaster_wall.kit.json` (`core:plaster_wall`) sets
`frame` `core:oak_dark_painted`, `panel` `core:limewash_plaster`, `rail` 0.24, `panel_thickness` 0.14 and `mid_post`
true (a dark post at every cell's centre, plaster panels between, as in the concept art), and outputs all seven variants as `assets/kit/plaster_wall_<variant>.glb`. Its door output is
`plaster_door`'s `visual`, as `wood_door` draws `core:wood_wall`'s.

### The fence blueprint (`core:fence`)

`core/data/kits/fence.kit.json` is a template with the wall's shape at fence size: a capped post at the cell centre
(`core:box` plus `core:pyramid_cap`) and four arms (`arm_n`, `arm_e`, `arm_s`, `arm_w`), each a `core:fence_rails`
piece (a lower and an upper rail along +X from the post, `length` 0.5 = cell centre to cell edge). Params: materials
`post` (`core:oak_beam`), `rail` (`core:oak_plank`), `leaf` (the gate leaf, `core:oak_plank`) and `hardware` (gate
hinges and latch, `core:dark_iron`); `height` (post height under its cap, 1.0), `post_width` (0.13), `rail_low` and
`rail_high` (the rails' bottoms, 0.36 and 0.74), `rail_height` (0.13) and `rail_thickness` (0.045) (model pass B1: flat
boards, not bevelled sticks).

Variants: `cross`, `t`, `corner`, `end`, `straight` (the post and its east and west arms: a fence shows a post every
metre) and `gate`. Its `connections` table is the wall's, except mask 0 (a lone piece) draws `straight` in the
player's rotation (a fence has no `isolated`). `gate` replaces the post and arms with one `core:fence_gate` piece:
two capped gate posts at the cell's west and east edges (`height` + 0.12 tall), and between them the
`core:fence_gate_leaf` piece at the hinge (x = 0.16, `"node": "door_leaf"`, so it swings like a door): two stiles,
three rails and a diagonal brace, with strap hinges on both faces and a latch. It spans the cell along X like
`core:wall_door`, so a gate def uses `"connections": { "family": "fence", "ports": 10, "orient": "auto" }` and the
fence on either side meets its posts.

`core/data/kits/wood_fence.kit.json` (`core:wood_fence`) is the instance core draws, with outputs
`assets/kit/wood_fence_{straight,end,corner,t,cross,gate}.glb` (222 / 142 / 230 / 310 / 390 / 592 triangles). A
painted or iron fence is one more instance file with other materials (and, say, a taller `height`).

### Floor slabs

`core:wood_floor` and `core:tile_floor` are plain kits: one `core:box` slab 1 x 0.03 x 1 at the cell centre (bevel
0.004), in `core:honey_oak_floor` and `core:stone_tile`, built to `assets/kit/wood_floor.glb` and `tile_floor.glb` (44
triangles). The boards and tiles are the texture, so a floor cell costs one slab. A floor in another wood or stone is
one kit file naming another material.

### Edged floors (`core:edged_floor`): stone edging on paths

Owner 2026-10-23: *"make the edges of the roads/stones look better so there's not this harsh falloff ... like stone
edges"*. `core/data/kits/edged_floor.kit.json` is a template: an optional slab (`if: $slab`, the plain floor slab
above) plus one `core:edge_stones` row on each side (`edge_n`, `edge_e`, `edge_s`, `edge_w`). `core:edge_stones`
(`kit_pieces/edge_stones.json`, Stone) is seven wobbled, smooth-shaded stones of varied width, height, depth and turn
along +X from x = 0 to 1 (params `height` 0.075, `depth` 0.17, `bevel` 0: model pass B1, a bevel costs 44 triangles a
stone for no read at play zoom). Variant `m<mask>` drops the rows of the
sides `<mask>` joins (bits 1 N, 2 E, 4 S, 8 W), and the `connections` table maps every mask to its own variant
unturned, so the slab's texture never rotates and neighbours stay seamless. `m15` (joined all round) is the slab
alone; `m0` (a lone cell) has all four rows. A row sits on the side's outer band, reaching `edge_out` past the cell
edge to hide the cut.

| param | default | meaning |
|---|---|---|
| `slab` | true | draw the slab; false gives edge stones only (a painted road) |
| `surface` / `edge` | `core:flagstone` / `core:kerb_stone` | kit materials of the slab / the edge stones (`kerb_stone`: grey-beige, a tone per stone) |
| `edge_height` | 0.075 | the tallest stone (the slab is 0.03, so stones stand 2-5 cm proud) |
| `edge_depth` | 0.17 | the row's width across the side |
| `edge_out` | 0.03 | metres the row reaches past the cell edge |

Instances: `core:stone_paving` (defaults; outputs `stone_paving_m0..m14.glb` and `m15` -> `stone_paving.glb`, the
pre-edging slab byte for byte; 44 to 704 triangles) and `core:dirt_road_edge` (`slab` false, `edge_height` 0.07,
`edge_out` 0; outputs `dirt_road_edge_m0..m14.glb`, 220 to 660 triangles). **A variant whose `if` parts all drop
(`m15` with `slab` false) needs no output: its mask draws nothing** (`KitTemplates.connection_variants` writes
`visual = ""`); any other missing output is still an error. A structure uses it with
`"connections": { "family": "path", "ports": 15, "kit": "<instance>", "joins": ["bridge"] }`; every core road
(dirt road, pale stone road, ancient road) is family `path`, so roads meet with no stones across the join. Stone paving
is family `paving` (2026-11-08): it keeps its kerb against a road, and `dirt_road` joins `paving` so the road side
draws no second row. Tile and wood floors carry no connections: indoors they stay plain. Your own edged floor: an instance with
your materials (say `"surface": "my_mod:cobble", "edge": "my_mod:granite"`), `bin/kit-build.sh` it, and point a
floor def's `connections.kit` at it. Gate: `core/tests/structures/edge_stones.test.lua`; renders
`tmp/kit-ab/edges/patch_v3_*.png`.

By design an instance draws parts only: a template cannot declare `sockets`, `modular` or `particles` (`sockets: a
template cannot declare sockets (instances draw parts only)`), since their readers take a kit as written.

## Editing ops (KitEdit)

`KitEdit` (global, `core/scripts/systems/kitbash/kit_edit.lua`) holds the kit edit operations. They are **the API the
Duskwind editor and the S1c CLI/MCP use**, so an agent edits a kit exactly as a person does. Each takes a kit def and
returns a **new** def (the one passed in is never changed), or `nil, errors` with positioned errors
(`{ { path, message } }`). An op checks its own arguments and the part it touched (`KitBash.check_part`); the whole
kit is checked by `KitBash.validate` where it is committed (`KitDocument`'s `apply` refuses anything invalid).

| Op | Does |
|---|---|
| `add_part(kit, spec)` → kit, id | appends `spec` (`piece` / `primitive` / `generator`, `params`, `at`, `rot`, `material`, optional `id`). The id is `spec.id` or the kind's name (`core:box` → `box`), made unique as `box_2`, `box_3`… |
| `move(kit, id, delta, old_at?)` | adds `delta` (three numbers) to `at`. A whole result is written in `old_at`'s numeric form per component (`2.0` stays a float, `0` an integer; default: the current `at`), so a caller nudging away and back passes the value it started from and the text comes back byte-identical |
| `set_transform(kit, id, at?, rot?, old_at?, old_rot?)` | sets either or both (`old_*` as for `move`) |
| `rotate(kit, id, axis, degrees)` | turns the part about the **kit's** `x`/`y`/`z` axis after its current rotation; `rot` stays YXZ Euler degrees |
| `mirror(kit, id, axis)` → kit, id | adds a mirrored copy: position negated on `axis`, rotation mirrored to match |
| `duplicate(kit, id)` → kit, id | adds a copy under a fresh id (`post` → `post_2`) |
| `remove(kit, id)` | removes the part and strips it from every variant's `remove` and `set` keys (a variant that `add`s a part of the same id keeps its keys). The last part cannot be removed (`parts`) |
| `set_material(kit, id, material)` | `nil` inherits (piece references only) |
| `set_param(kit, id, key, value)` | checked against the part's schema (`parts[1].params.size: expected 3 numbers`); `nil` restores the default |
| `set_instance_param(kit, key, value)` | a kit **instance**'s template param (`kit_edit_instance.lua`): `key` must be one of the template's `params` (`params.nope: unknown parameter`), `value` must pass that param's schema (`params.height: expected a number`); `nil` removes the key, so the template default builds (the last one removed drops `params`). A whole number keeps the numeric form of the value it replaces (`7.0` from a JSON hop is written `7` for an int param). A kit that is not an instance is refused (`template: not a kit instance`) |
| `snap_to_socket(kit, id, socket, target_id, target_socket)` | turns and moves the part so its socket sits on the target's socket, facing it (both sockets resolved with their part's params) |

**Particle entries** (`kit_edit_particles.lua`; the kit's `particles`, see "Particles" below) have four more ops. An
entry is named by its `name`, else its `id`. The add / move / set results' `particles` are checked **strictly** (an
unknown effect or condition is refused; a remove only drops an entry and is not re-checked), so an op never returns a kit `bin/kit-build.sh --check` would reject.

| Op | Does |
|---|---|
| `add_particle(kit, spec)` → kit, name | appends `spec` (`id`, optional `socket`, `at`, `when`, `name`, `enabled`). The name defaults to the id, made unique as `core:x_2`, `core:x_3`… (only a name that differs from the id is written). A kit with no `particles` gets the list |
| `move_particle(kit, name, delta, old_at?)` | adds `delta` to the entry's `at` (absent = `[0, 0, 0]`), with `move`'s numeric-subtype rule. ⚠ An entry with NO `at`, nudged away and back with no `old_at`, keeps an explicit `"at": [0, 0, 0]` afterwards (the file is not byte-identical): the op cannot tell "absent" from "[0, 0, 0]" on the way back |
| `set_particle(kit, name, field, value)` | `field` is `id`, `socket`, `at`, `when`, `enabled` or `name` (anything else is refused at `field`); `nil` removes an optional field; `enabled = true` **removes** the key, so a toggle off and on is byte-identical |
| `remove_particle(kit, name)` | removes the entry; removing the last one drops the `particles` key |

An unknown entry name is refused at `particles`; a bad value at the entry (`particles[2].socket: no socket head.nope
in any output`).

Errors name where: an unknown part is at `parts`, a bad argument at its name (`delta`, `axis`, `socket`,
`target_socket`), a bad value at the part (`parts[2].material`). Ops that add a part also return its id.

Numbers in `at` / `rot` are cleaned of float noise (`89.99999999999999` → `90`), and each component keeps the
**numeric subtype of the value it replaces**: a `2.0` in the file stays `2.0`, an integer stays an integer (a new
whole number with no old value is an integer). The kit text is canonical JSON, where `2` and `2.0` differ, so a no-op
edit (or a nudge there and back) leaves the file byte-identical. `KitEdit.clean(v, old)` is that rule.

⚠ A mirrored copy mirrors the part's **placement**. Geometry that is not symmetric on that axis in the part's own
frame comes out rotated, not reflected: kits have no negative scale. Sockets are a piece's own (primitives and
generators have none) and sit at the piece's default size.

## Kit materials

A kit material is `<mod>/data/kit_materials/<name>.json` (`format: "kit_material"`, `version: 1`). It is either a
**recipe** (a graph of nodes, rendered at build time into a PNG) or an **image** (a mod-relative `.png`; give exactly
one of `recipe` or `image`). Later mods override a material by id; a `kit_material_types` filter can edit the set. Fields: `id` (`mod:name`), `texel_density`
(int 16..4096, default 256), `roughness` (0..1, default 0.85), `emission` (0..16, default 0: the layer glows
albedo × emission; a structure's light `emission_boost` scales it per model), `opacity` (0.05..1, default 1; 2026-10-27:
below 1 the material's faces draw in each kit model's second, translucent surface (`kit_surface_glass.gdshader`: blended,
no depth write, both sides, no shadow): glass. A model with glass costs one more draw; one without costs nothing),
`soft` (0..1, default 0; 2026-11-19, dungeon light shafts: only on a translucent material) turns the glass into a volume
of light or mist: the layer draws ADDITIVE (emission only, `opacity` is its strength), its faces fade at grazing angles
so the silhouette has no outline, its flat caps are hidden, and it fades in over the first 0.9 m above the model's
floor and out to nothing by 5.6 m, with a slow band of drift moving up it. `frontier:light_beam` and `frontier:sun_beam`
(the delve light shafts) are the first users,
`tint` (`#rrggbb`, default white), `outputs.albedo`
(and `outputs.roughness` when the recipe outputs roughness), `roughness_image` (image materials). Output and image
paths are mod-relative `.png` files. At runtime every material is one 512x512 RGBA8 layer. Core's recipe materials:
`core:oak_plank`, `core:oak_beam`, `core:rope` (stretched noise, hemp brown), `core:dark_iron`, `core:brass`,
`core:crystal`, `core:sandstone_block`, `core:sandstone_dressed`, and (2026-10-23, the Tripo rebuilds) `core:pale_wood`
(bleached table-top grain), `core:linen`, `core:wool_red`, `core:enamel` (cream stove panels), `core:cast_iron` (warm
grey) and `core:ember` (amber firebox glass, no emission: the Tripo stove's window is painted, not lit); `core:solar_cell`
(cyan-blue crystal: a faint large-scale `core:cells` tone, and sparse thin dark cracks -- a fine `core:cells` `edge`
kept only where a noise is low and near a large-facet border, so short branching fragments run inward; `emission` 0.3, 420 px/m; the cell geometry's
shallow pyramid gives the corner-to-corner facets) with its unlit twin `core:solar_cell_off` (the same pattern, dark teal), `core:crystal_dim` (the crystal colour, darker, no
emission: an unpowered orb or screen) and `core:leather`. For the showcase village (2026-10-23): `core:plaster` (warm
off-white: a mottle, broad faint stains, and hairline `core:cells` cracks softened by `core:edge_wear`), `core:dark_oak`
(near-black oak grain for the plaster wall's posts and rails), `core:honey_oak_floor` (`core:planks` boards, 1/6 m wide
and 1 m long, staggered, times a grain noise along the boards; 512 px/m) `core:flagstone` (grey-beige flagstones: a `core:cells` `cell` tone ramp times a darker `edge` joint ramp, 3 x 3 irregular stones per 1 m cell (512 px/m), about 0.33-0.5 m each; showcase CP3 made them larger and greyer, since the showcase look warms and saturates them) and `core:stone_tile` (light grey 0.5 m square tiles at 512 px/m, `core:planks` with
`stagger` 0, grout darkened by `core:edge_wear`, times a grit noise). For the showcase furniture: `core:steel` (cool
pale grey, the safe's body) and `core:lantern_glass` (warm amber, `emission` 0.8: the lanterns' glass). For the showcase outdoor props: `core:cloth` (cream canvas: a fine weave noise times broad soft folds; the market stall's canopy) and `core:cloth_stripe` (the same canvas in red and cream bands, a `core:planks` row pattern: the tile edge adds one red seam stripe), `core:grey_stone` (cut grey stone: a `core:cells` tone with thin darker chips, times grit), `core:gunmetal` (mid grey metal: the battery and the ingots) and `core:pool_water` (glossy blue, roughness 0.06: the fountain's still water) and `core:crystal_soft` (the fountain's crystal: a deeper cyan ramp than `core:crystal`, `emission` 0.12, so it stays saturated cyan by day; the def's night-only light `emission_boost` 12 brings the glow back at night). For the stockpile items (2026-10-25; owner: soft tones, rough hand-made forms): `core:bark` (warm brown, fine fissures along the log over a broad tone) and `core:soft_stone` (neutral grey mottle and faint grit, no crack lines: a worn block, not a cut one). Both are held at the value and saturation of `core:oak_beam` / `core:grey_stone`, the structures' wood and stone (`bin/check-item-tone.sh`). `core:crystal_calm` (a calm, lighter teal: the stockpile crystals' tips over `core:crystal_dim` bases; no emission of its own). `core:tunnel_dark` (near-black grit, roughness 1: the mine entrance's mouth, 2026-10-29).

**Floor vs furniture wood (2026-11-20, owner: furniture "bleeds into" the floor).** The wood floor draws
`core:floor_oak_boards`: the walls' Higgsfield `oak_boards.png` with `tint` `#a89a8c` (mean value 0.84 -> 0.55), so the
furniture's `core:oak_painted` (V 0.81) reads against it; walls and fences keep `core:oak_boards`. Gate:
`bin/check-wood-roles.sh` (each floor kit vs the most-used wood material of each furniture kit, |dV| >= 0.15, measured the
way `kit_surface.cpp` draws it: PNG x tint in sRGB bytes, mean in linear light). A mod retinting either side keeps it
green or learns why.

A recipe is `{ nodes = { name = { node, params, input | inputs } }, output = { albedo = name, roughness = name } }`.
Nodes list their inputs by node name (`input` for one, `inputs` for several); a cycle, a missing node or the wrong
number of inputs is a positioned error, and a bad material is logged and dropped at boot.

Built-in nodes run in C++ (`KitTextureGraph`, 16..1024 px square; the build renders 512); all tile in both directions, and gray nodes write the same value to R, G and B.

| node | inputs | params (default) | output |
|---|---|---|---|
| `core:noise` | 0 | `scale` vec2 1..256 ({4, 4}), `octaves` 1..8 (4), `persistence` 0..1 (0.5), `seed` int (0) | Value noise, octaves summed and normalised to 0..1. Octave `o` has `scale << o` cells across the tile. Each `scale` component is rounded to the nearest whole number, at least 1 (a fraction would break tiling). |
| `core:planks` | 0 | `rows` 1..64 (4), `segments` 1..16 (2), `gap` 0..0.45 (0.04, fraction of a row), `stagger` 0..1 (0.5), `variation` 0..1 (0.25), `seed` int (0) | 0 in the gaps (the vertical gap is as wide in pixels as the row gap, capped at 0.9 of a board); elsewhere `1 - variation * random` per board. `stagger` is snapped to the nearest multiple of `1 / rows`, so the row after the last lines up with the first and the tile repeats vertically (rows 3, stagger 0.4 renders as stagger 1/3). |
| `core:cells` | 0 | `scale` vec2 1..64 ({4, 4}), `jitter` 0..1 (1), `output` cell/facet/edge (cell), `width` 0.001..1 (0.08), `slope` 0..4 (0.6), `seed` int (0) | Voronoi cells, one jittered point per grid cell, wrapping: crystal facets, flagstones, scales, cracks. `cell`: a tone per cell. `facet`: that tone plus a per-cell planar slope of `slope` per cell (an angled face catching light). `edge`: distance to the nearest cell border over `width` (in cells), 0 on the border and 1 from `width` in; through a `color_ramp` it draws crack lines or rim highlights. Nodes with the same `scale`, `jitter` and `seed` share their cells, so a facet tone, its cracks and its rims line up. |
| `core:color_ramp` | 1 | `stops` 2..8 colours | The input's red channel 0..1 mapped through evenly spaced stops. |
| `core:blend` | 2 | `mode` multiply/mix/add/screen (multiply), `amount` 0..1 (1) | Per channel: `a + (op(a, b) - a) * amount`, with input 1 as `a`. `add` clamps at 1; `mix` is `b`. |
| `core:edge_wear` | 1 | `width` 1..32 pixels (4), `amount` 0..1 (0.5) | `v * (1 - amount * (1 - blur))`: a box blur of the input's red channel (radius `width`, wrapping) darkens it near its dark edges. |

**Composite nodes.** A mod adds a node with `KitMaterials.register_node(id, { inputs = n, params = schema,
graph = { nodes = ..., output = name } })`. Inside `graph`, a param value `"$name"` is replaced by the caller's
param and `"$in1"`, `"$in2"` name the node's inputs. Composites expand into built-ins before rendering (nesting
limit 8). `KitMaterials.unregister_node(id)` removes one, `KitMaterials.flatten(recipe)` shows the expansion and
`KitMaterials.catalog()` lists every enabled material (published to `render.kit.materials`). Also:
`KitMaterials.get(id)`, `KitMaterials.validate(def)` (a list of `{ path, message }`), `KitMaterials.node(id)`,
`KitMaterials.node_ids()`.

## Building

**In this library:** `kitbash build <data_dir>... --out <dir> [--check] [--allow-failures]` builds every kit's
outputs from the data dirs (later dirs override earlier by id) into `<dir>/<outputs path>`, prints each failure as
`FAILED kit <id>: <path>: <message>` and `built N, failed M`, and exits 1 when M > 0 (unless `--allow-failures`), 2 on
bad usage. `--check` builds and encodes everything and writes nothing. Kit materials are not rendered (no recipe
renderer yet). The rest of this section is senchara's tool, kept for the format notes it carries.


```sh
./bin/kit-build.sh game/data/mods/<mod>/data/kit_materials/<name>.json   # renders outputs.albedo (and roughness)
./bin/kit-build.sh game/data/mods/<mod>/data/kits/<name>.kit.json        # builds one GLB per outputs entry
./bin/kit-build.sh game/data/mods/<mod>/data/kits/<template>.kit.json    # a template: rebuilds every enabled mod's instance of it
./bin/kit-build.sh <file> --mods=core,mymod                              # replace the booted mod list
./bin/kit-build.sh <file> --check                                        # validate only: writes NOTHING
./bin/kit-build.sh game/data/mods/<mod>/data/particles/<name>.json       # an effect file: always check-only
```

**`--check`** runs exactly the validation a build runs (a kit is also meshed, so a broken part is caught; a kit
material's recipe is rendered in memory, so a node the renderer does not know reports `recipe: …`) and
prints `ok <id> (kit, check only: nothing written)`; no GLB or PNG is touched. A kit's `particles` are metadata, so
**a particles-only edit needs `--check`, never a rebuild**: edit the JSON, run `--check`, and the running game picks
the change up through live reload. The kit's particles are checked at the editor level (an unknown effect or
condition is an error: `particles[1].id: unknown particle effect mymod:nope`), not the boot level (a warning).
An **effect file** (`data/particles/*.json`) is accepted too, always check-only (`ParticleValidate`, positioned:
`emit.amount: expected a whole number`). This is the agent path for particles: data + the `KitEdit` particle ops
(above) + `--check`; S1c's `editor-tool.sh validate` will be `--check` for every editor kind.

The tool boots the mods headlessly (`core,ui,frontier` plus the file's own mod, so your registered primitives,
generators and nodes count), validates the file with the same Lua the game runs and writes every output into the
mod the file lives in: the `/mods/<id>/` segment of its path, which must be that loaded mod's own folder. Output
paths go through the same guards as every mod read (mod-relative, no `..`, inside the mod). Each written file
prints `built <path>` (a GLB adds its triangle count); errors print `path: message`, the same positioned errors as at boot.

- **Kit material:** the recipe renders at 512x512 (the runtime layer size) to the `outputs` PNGs. An `image`
  material has nothing to build.
- **Kit:** each output is a GLB with one surface per kit material: geometry plus material ids, **no images**. Each
  surface's glTF material carries `extras.kit_material` (the id; glTF names lose `:`) and, as its flat
  `baseColorFactor`, the mean colour of the material's albedo PNG, so a plain glTF viewer shows the model in roughly
  the right colours. See **Textures** below.

### Baked shading (2026-11-27, this library)

Every built output carries **per-vertex ambient occlusion and sky visibility** as glTF `COLOR_0` (FLOAT VEC4) =
`(ao, ao, ao, sky)` (`core/bake.hpp`): rgb darkens corners in a plain glTF viewer too; the runtime reads `r` and `a`
(docs/runtime.md). From each vertex, 64 rays over its hemisphere (a fixed, trig-free direction set: the same bits on
every platform; `bake.cpp` builds with `-ffp-contract=off`) are cast against the output's own triangles in a BVH:

- `ao`: 1 minus the cosine-weighted share of rays that hit within the AO length (0.1 x the output's bounding diagonal,
  0.25..1.5 m), each hit weighted `1 - t / length`. Either face of a triangle blocks (kit parts overlap: a board sunk
  in a post is blocked by the post); a vertex lying on another part's face is blocked by it only where the ray enters
  that face's front (a floor corner at a wall's foot is ~0.5, not 0). Materials with `opacity` < 1 cast nothing.
- `sky`: the share of the sky the vertex sees past the whole model, cosine-weighted (1 = open and facing up, ~0.5 an
  open wall, 0 under an eave or facing down).
- **Pieces that tile** bake as if their neighbour were there: a `modular` kit's output is baked with copies of itself
  at +-its length along x (`start_length` / `step` / `end_length`); a kit with `connections` or a `template` (walls,
  fences, paths, joined tables: 1 m cells) with copies at +-1 m in x and z. So a joint gets the same AO on both sides
  (no dark line where pieces meet), and a **joining face** -- one on a joint plane (x = 0 or the period, z likewise)
  facing along that axis -- stays open (ao 1): it is hidden inside a run and seen only at its end. Limit: the copy is
  the piece itself, so a corner next to a straight bakes against a corner.
- Cost: core's 366 GLBs build in ~26 s instead of ~7 s (`kitbash build --check`), +16 bytes per vertex in the GLB.

Kit materials take two fields for the runtime's normal maps: `normal_image` (a mod-relative tangent-space `.png`,
OpenGL convention) and `normal_strength` (0..8, default 1; 0 = flat). Without `normal_image` the runtime derives the
map from the albedo (docs/runtime.md "Normal maps").

### Textures: stored once, never in a GLB (2026-11-19)

A kit material's pixels live in exactly one place: its PNG in `<mod>/assets/kit_materials/` (`image`, or the recipe's
`outputs.albedo`). The game packs every catalog material into **one** texture array at the first kit model (At runtime,
below) and draws every kit surface from it by layer index, so a texture costs its 512x512 layer once however many
models use it. A kit GLB therefore embeds no image. Until 2026-11-19 each GLB carried a copy of every albedo it used:
309 GLBs held 1400 images of only 105 distinct PNGs (352 of 363 MB). The game discarded them at load, but parsing
them still cost ~13 ms per GLB (all 309: 4.0 s, now 0.1 s). Rebuilt without
them the same 309 GLBs are 26.7 MB, with byte-identical geometry (`docs/art/2026-11-19-model-pass/texture-sharing.md`).

- `bin/check-kitbash.sh` fails when any GLB under `game/data/mods` whose materials carry `extras.kit_material` declares
  `images` (`tests/kit_glb_images_check.gd`). A GLB built by an older binary or exported by hand fails there; rebuild it
  with `bin/kit-build.sh`.
- Renderers outside the game read the catalog the same way: `bin/kit-compare.sh` / `bin/kit-gauntlet.sh` paint a kit
  surface with its kit material's PNG when the GLB has no image (an older GLB from git still renders from its own).
- The editor's live preview and thumbnails build the mesh in memory (`KitGlb.scene`) and still show the albedo PNG;
  only a written GLB drops it (`KitGlb.write`).

**The CLI and the editor share one build core**, `KitBuildService` (`build_text(lua,
text, mod, is_kit)` → `{ code, lines, built }`, plus `build_missing_materials` for the editor): the CLI (`EditorToolsCli.kit_build`, C++, behind the
`game/tools/kit_build.gd` `-s` entry) only parses its arguments, boots the mods and checks the file is inside its mod. The Duskwind Editor's Kitbash **Save**
calls the same core in-process (kitbash-editor.md → Save = build), so a kit saved there gets exactly the GLBs this
tool would write, and any recipe material PNG it uses that is missing is rendered too.

Exit codes: `0` built (or valid, with `--check`), `1` the file has errors, `2` the tool died (bad usage, no such file, a file outside its mod,
Godot crashed or hung; a hung run is killed after 240 s). Outputs are build products: **commit the PNGs and GLBs**,
since the game only loads them and never runs the build.

## Rebuilds of Tripo models

Every model is a kit model (owner's standing rule). A structure that drew a Tripo GLB is rebuilt in kitbash to look like
the Tripo model does NOW (its silhouette, proportions, colour blocks and key details, not the concept art it came
from), and its def points at the kit output. **Since 2026-10-31 every structure and building model is a kit model**
(owner: "remove these models (or any) that aren't done from our kitbash editor"): the last Tripo models, `pillar.glb`,
the old wall/door GLBs and the crystal floor planes are deleted, `game/assets/structures/tripo/` is gone, and two gates
hold the line: `core/tests/structures/kit_models_only.test.lua` (KMO: every `visual`, `visual_unpowered`,
`visual_variants` and variant visual of every structure and building def is a `mod://<mod>/assets/kit/*.glb`; roads
are the one exception, owner 2026-10-21) and `bin/check-structure-visuals.sh` (no GLB left in the old folders). The
Tripo sources the `tripo/x.glb` examples below name live only in git history (`git show <sha>:game/assets/...`).

**Resource nodes too (2026-11-13, owner: the Crystal Outcrop "looks completely out of place and small"):**
`frontier:crystal_outcrop` was the rock-spire GLB tinted pink, 0.7 m tall. It is now a kit
(`frontier/data/kits/crystal_outcrop.kit.json`): four wobbled stones and seven `frontier:crystal_point` pieces (a
6-sided `core:crystal` / `core:crystal_calm` shaft plus a pointed tip; params `length`, `radius`, `tip`) leaning
12-24 degrees outward, 330 triangles, drawn at scale 0.95 (about 0.9 m wide, 1.25 m tall). A mod restyles it by
overriding the art asset or the kit; `frontier:crystal_point` is reusable for any crystal growth.

**Compare first, then iterate:** `bin/kit-compare.sh <kit-glb | mod:kit_id[@output]> <reference.glb> <out.png>` (headless
Blender; `bin/lib/kit_compare.py`) writes an A/B sheet, reference row over kit row, in three views at one shared
orthographic scale per view: the game's 3/4 (pitch 55, yaw 32), the side from +X and the top (north up). Both models
keep their own origin, so an offset or a footprint overrun shows. The studio light is raised 1.1 stops so a lit face
reads near its albedo, as under the game's sun (before 2026-11-06 every kit read grey and washed out). Glow is shown: a flat-lit emission pass (a Tripo
model's emission texture; a kit surface's albedo x its kit material's `emission`) is added over the lit albedo, so a
lit output and its `off` twin read differently. It prints each model's bounds in Godot axes and its
triangle count (`BOUNDS kit red_bed.glb: x 0.025..0.975 y 0.000..0.625 z 0.035..1.965 tris 1076`). A kit id resolves
to its built output (`base`, else the first; `@name` picks one), so build the kit first. Render the Tripo model
against itself first (`kit-compare.sh tripo/x.glb tripo/x.glb ...`) to study it. `BLENDER_PATH` overrides
`/Applications/Blender.app/Contents/MacOS/Blender`. A fourth argument `x,z,size` adds a close-up column: the top view of a
`size`-metre square centred on Godot (x, z), to judge a texture (`kit-compare.sh core:solar_array tripo/solar_array.glb
out.png 0.45,0.6,1.1`). Exit 0 written, 1 bad arguments or a missing file, 2 Blender died. `bin/kit-gauntlet.sh` ("Model pass" below) adds a BEFORE row and a game-zoom column.
**A concept sheet as the reference:** pass a `.png` instead of the reference GLB and the sheet is shown, fitted to the
sheet width, above the kit row (nothing is rendered for it). `KIT_COMPARE_VIEWS='title:pitch:yaw,...'` replaces the
three views; a vehicle faces +X, so its concept-style views are
`KIT_COMPARE_VIEWS='hero 3/4:18:140,side:0:180,top:90:0,game 3/4:55:32'` (the 2026-11-05 vehicle sheets use exactly
that).

| def | kit (output) | from | kept from the Tripo model |
|---|---|---|---|
| `bed` (1x2) | `core:red_bed` (`assets/kit/red_bed.glb`), an instance of the `core:bed` template | `tripo/bed.glb` | head at z 0, pillow under the `sleep_pose` head (0.5, 0.47, 0.32); blanket drapes over the side rails and foot; 1076 triangles |
| `dining_table` (mask 0; joined masks draw its variants `end`, `straight`, `corner`, `t`, `cross` → `dining_table_<variant>.glb`: the top and rims run to each joined edge, iron legs and caps only at free corners) | `core:dining_table` (`assets/kit/dining_table.glb`) | `tripo/table.glb` | top 0.7246, slab x 0.048..0.952, z 0.04..0.96 (the SIT DEPTH TABLE FRONT probe samples that near edge); every variant keeps the top height and its free edges |
| `solar_array` (5x4) | `core:solar_array` (`solar_array.glb`, `off`: `solar_array_off.glb`) | `tripo/solar_array.glb` | six fat-framed crystal modules (a shallow pyramid on each cell for the Tripo's corner-to-corner ridges) tilted about 16 degrees to the south on two A-frames with brass hubs and angled foot plates; owner ruling 2026-10-17: drawn 1.25x (x -0.435..4.435, z -0.29..3.29 about the old 4x3); 2026-10-30 (owner: "this stacking shouldn't be able to happen") the footprint grew to 5x4 and the parts moved +0.5 m in x and z, so the model (x 0.065..4.935, z 0.21..3.79) fits it and two neighbours never draw over each other. A kit drawn by a structure fits its footprint: check-structure-visuals' `KIT_OVERHANG` is empty |
| `research_desk` (building, 3x3) | `core:research_desk` (`research_desk.glb`, `off`: `research_desk_off.glb`) | `tripo/research_desk.glb` | desk across the north (top 0.55 m), orb device, books, screen, stool to the south; screen and orb glow |
| `stove` | `core:stove` (`assets/kit/stove.glb`), a 20-sided drum with curved enamel side plates, a barred firebox and splayed bracket feet | `tripo/stove.glb` | chimney cap at (0.745, 1.42, 0.157), where `core:stove_smoke` rises |
| `biolab` (building, 6x6) and `biolab_frame` | `frontier:biolab` (`frontier/assets/kit/biolab.glb`, `off`: `biolab_off.glb`) | `tripo/biolab.glb` | 2026-10-31: a deck of cracked khaki slabs (top 0.42) on an iron base, rim beams with brackets and corner blocks; a canvas tent over the north row (back and west canvas, flat roof 2.76-2.88, two ochre stripes) sheltering a counter with ochre doors, a potted plant, flower pots and two specimen bell jars; a north-east shelf; an east counter with posts, a stool, a plant and a glowing crystal device (the only part the `off` output dims); 3736 triangles |
| `fabricator` (building, 2x2) and `fabricator_frame` | `frontier:fabricator` (`fabricator.glb`, `off`: `fabricator_off.glb`) | `tripo/fabricator.glb` | 2026-10-31: a khaki bench (top 0.9) on iron legs with brass feet, a dark work plate with a brass target ring, a glowing front screen and two drawers, a crystal tank at the back right, a riser and brass shoulder, a khaki arm out to a drill head with a glowing collar. The Tripo model overhung its 2x2 by 0.19 m each side; the kit fits it (x 0.01..1.99); 1906 triangles |
| `supply_depot` (4x4) | `frontier:supply_depot` (`supply_depot.glb`) | `tripo/supply_depot.glb` | 2026-10-31: the same ring of khaki crates (iron corner posts, ochre straps, slatted dark windows) and four iron barrels with brass bands round an open middle the stockpile zone fills; 3964 triangles |
| `campfire` | `core:campfire` (`campfire.glb`) | `tripo/campfire.glb` | 2026-10-31: eleven rounded `core:field_stone` stones round an ash bed and coals, five `core:bark` logs; drawn inside its cell (the Tripo ring overhung it by 0.075 m); flame / embers / smoke particles unchanged; 932 triangles |
| `butcher_spot` | `core:butcher_spot` (`butcher_spot.glb`) | `tripo/butcher_spot.glb` | 2026-10-31: a flared bark stump (top 0.55) with a pale cut face and growth rings, a cleaver stuck in it; inside its cell; 448 triangles |
| `wood_pillar` | `core:wood_pillar` (`wood_pillar.glb`) | `pillar.glb` | 2026-10-31: the old untextured pillar's silhouette (0.24 m shaft, 0.3 m plinth and cap, 2.5 m) in `core:dark_oak` with iron bands; 256 triangles |
| `realm_beacon` (5x5) | `core:realm_beacon` (`realm_beacon.glb`) | `tripo/realm_beacon.glb` | 2026-10-31: a dark field-stone block base, two sandstone tiers with a brass inlay, six stone pylons with brass caps and glowing eyes, an iron hub with brass prongs and a 1.75 m glowing crystal; inside its 5x5 (the Tripo overhung it by 0.5 m); 1984 triangles |
| `sculpture` (2x2) | `core:sculpture` (`sculpture.glb`) | `tripo/sculpture.glb` | 2026-10-31: a hooded seated figure in `core:field_stone` with brass seams on a round block plinth, holding a glowing crystal out to the south (the def's light, height 1.6); 1230 triangles |
| `sleeping_spot` | `core:sleeping_spot` (`sleeping_spot.glb`) | `tripo/sleeping_spot.glb` | 2026-10-31: a canvas bedroll with a strapped roll at the head (north: the `sleep_pose` head z 0.13) and a folded `core:wool_olive` blanket at the foot; 298 triangles |
| `crystal_floor` (`visual_variants`) | `core:crystal_floor` (`crystal_floor_1.glb`, outputs `tile_2`..`tile_5` -> `crystal_floor_2..5.glb`) | `floors/crystal_floor_<n>.glb` | 2026-10-31: one 1 x 0.02 x 1 slab per cell painted with an `image` kit material `core:crystal_floor_<n>` (512 px, `texel_density` 512): the owner's painted tiles, cut by `./bin/build-floor-tiles.sh` into `core/assets/kit_materials/crystal_floor_<n>.png`; 12 triangles |

New kit materials for these (2026-10-31): `frontier:khaki_panel` (warm khaki with sparse hairline cracks: the Tripo
frontier models' cracked panels), `frontier:ochre_paint` (worn ochre: doors, straps, canvas stripes), `core:field_stone`
(warm grey stone with faint chips: campfire stones, the beacon's base, the sculpture), `core:wool_olive` and the five
`core:crystal_floor_<n>` images. Each kit was written by a short script and committed as data; edit the JSON and rebuild
with `./bin/kit-build.sh <mod>/data/kits/<name>.kit.json`. The A/B sheets are in `docs/art/kitbash-rebuilds-2026-10-31/`.

**A bed in another colour is one instance file.** `core:bed` is a template with material params `frame`
(`core:dark_iron`), `panel` (headboard and footboard, `core:pale_wood`), `sheet` (mattress and pillow, `core:linen`) and
`blanket` (`core:wool_red`). A green bed:

```json
{ "format": "kit", "version": 1, "id": "my_mod:green_bed", "template": "core:bed",
  "params": { "blanket": "my_mod:wool_green" }, "outputs": { "base": "assets/kit/green_bed.glb" } }
```

Build it with `bin/kit-build.sh`, then point a structure (or a variant of `bed`) at
`mod://my_mod/assets/kit/green_bed.glb`. The Tripo table was rotated about 12 degrees in its file; the kit table is
square to the cell, so joined tables line up.

**A glowing model and its unlit twin are one kit.** A def's `visual_unpowered` (drawn while the entity is not live)
names the kit's `off` output: a variant that only swaps the glowing parts' material.

```json
"variants": { "off": { "set": { "cell_11.material": "core:solar_cell_off", "cell_12.material": "core:solar_cell_off" } } },
"outputs": { "base": "assets/kit/solar_array.glb", "off": "assets/kit/solar_array_off.glb" }
```

## Furniture kits (showcase, 2026-10-23)

Plain kits (parts only, no template), each drawn by the structure of the same name (`core/data/structures/<name>.json`).
Every one is authored inside its footprint with its front (drawers, doors, dial) facing +z, like `core:wood_chair`, and
built from the same chunky bevelled boxes and materials as the Tripo rebuilds: honey `core:pale_wood` tops, oak bodies,
`core:dark_iron` straps and feet, `core:brass` pulls and trim. Rebuild one with `bin/kit-build.sh` and judge it beside a
related kit with `bin/kit-compare.sh <kit> <related kit's glb> out.png`.

| kit (`assets/kit/<name>.glb`) | footprint | triangles | look |
|---|---|---|---|
| `core:nightstand` | 1x1 | 518 | 0.56 m cabinet: a drawer over a door, pale top, iron corner straps |
| `core:chest` | 1x1 | 576 | banded oak chest: two iron bands over body and lid, brass lock, side handles |
| `core:dresser` | 2x1 | 904 | 1.66 m wide, six drawers in two columns, iron divider and corners |
| `core:wardrobe` | 1x1 | 690 | 1.97 m tall, two panelled doors, brass handles, iron hinges, cornice |
| `core:stool` | 1x1 | 408 | round oak seat with a leather cushion (top 0.465), four leaning legs, iron rungs |
| `core:table_lamp` | 1x1 | 478 | 0.48 m iron-and-brass lantern with `core:lantern_glass` |
| `core:standing_lantern` | 1x1 | 574 | the same lantern (x1.25) on a 1.2 m iron column, 1.77 m |
| `core:counter` | 1x1 | 500 | kitchen worktop (0.9 m), drawer over two cupboard doors, cutting board and bowl; 0.98 m wide so a row joins |
| `core:safe` | 1x1 | 751 | `core:steel` box (1.07 m), brass-framed door, combination dial, lever handle |
| `core:workbench` | 2x1 | 1518 | heavy oak bench with a lower shelf, a vise, planks and a hammer, a tool board with tongs, saw and square |
| `core:crafting_table` | 2x1 | 1188 | iron-framed cabinet with three `core:ember` gauges, papers and a book, and a crystal device (a `core:crystal` bipyramid in brass prongs) |

## Outdoor props (showcase, 2026-10-23)

Plain kits like the furniture above. The three structure kits are authored inside their footprints, front facing +z;
the four **stockpile art** kits are item art, so they are **centred on the origin** like any art model (an art model
is placed at the item's point, not on a cell corner), and no structure draws them. Generated by a scratch script and
committed as data; rebuild one with `bin/kit-build.sh`.

| kit (`assets/kit/<name>.glb`) | drawn by | footprint | triangles | look |
|---|---|---|---|---|
| `core:battery_box` | `battery` | 1x1 | 792 | `core:gunmetal` box on iron feet, dark iron corner posts and band, a cream `core:enamel` lid panel (the solar array's frames), two brass terminals (one crystal-capped), a brass label and a glowing `core:crystal` charge gauge in a brass frame, side handles; 0.87 m |
| `core:crystal_fountain` | `crystal_fountain` | 3x3 (all parts x1.4 since showcase CP3) | 1014 | a round basin of twelve bevelled `core:grey_stone` blocks on a stone step, a `core:pool_water` disc, a sandstone plinth with brass trim, two oak posts with brass clamps, and a six-sided `core:crystal_soft` (foot, shaft, point) with three shards: 2.98 m tall, turned 30 degrees so an edge faces the camera |
| `core:market_stall` | `market_stall` | 3x2 | 1400 | a `core:honey_oak_floor` deck, shelves of goods at the back under a sloping `core:cloth` canopy (back 2.3 m, front 2.0 m) with a valance, and a counter in front of it with crates, fruit, a basket, a cloth roll, a ledger and a crystal device (a crystal point and shards in a brass cradle). Output `striped` (`market_stall_striped.glb`) swaps the canopy and valance to `core:cloth_stripe` |
| `core:stone_blocks` | stockpile art (stone) | centred, ~0.7 x 0.7 m | 396 | six angular quarried blocks of varied size and tilt, alternating `core:soft_stone` and `core:grey_stone` so they differ in value (flat faces, bevel 0.018, wobble 0.014: broken faces and sharp edges), and three chips knocked off at the foot |
| `core:ingot_stack` | stockpile art (alloy) | centred, 0.4 x 0.4 m | 430 | five stepped cast bars (a `core:gunmetal` base under a narrower `core:steel` top), slightly varied lengths and angles, worn edges (wobble 0.005), `smooth`; no strap |
| `core:ore_crate` | stockpile art (crystal) | centred, 0.56 x 0.46 m | 934 | an open crate of three uneven `core:oak_plank` boards a side (varied widths, a hair out of true, wobble 0.004), dark iron corner brackets, a `core:dark_oak` bed and seven six-sided crystals: a darker `core:crystal_dim` base under a lighter `core:crystal_calm` tip |
| `core:log_pile` | stockpile art (wood) | centred, 0.84 x 0.6 m | 770 | five tapered `core:bark` logs (three below, two on top), 10 sides `smooth` with wobble 0.008, a darker `core:oak_beam` bark band each, uneven cut ends (a 9-sided wobbled `core:pale_wood` disc and a small `core:oak_plank` heartwood; the showcase tints both down to a muted tan) |

The stockpile kits become item art through an art style's `item_art` (`art_styles.md`), which names an art asset
(`data/art_assets/<name>.json`, `kind: "model"`, `source = { mod = "core", path = "assets/kit/<name>.glb" }`); core
does not map them in any shipped style. The showcase mod does (`showcase/data/art_styles/village_look.json` ->
`showcase:log_pile` / `stone_blocks` / `ingot_stack` / `ore_crate`, scaled 1.1-1.6 so a stack fills most of its cell): copy
those four asset files for your own style. Each also maps its kit surfaces (`materials`, slot `core_<kit material>`) to
`showcase:item_<kit material>` on `showcase:kit_item_shader`, the painted props' family (art-assets.md "Items on the
ground"); an unmapped surface draws the GLB's preview material. The kits are plain
data: edit and rebuild them like any kit.

## River-town models (2026-10-27)

Plain kits for the showcase river town's endgame look (`docs/art/concept/2026-10-27-endgame-colony-target-v1.png`),
each drawn by the core structure of the same name, authored inside its footprint, front facing +z, in the house
style (chunky bevelled boxes, `smooth` cylinders, flat-shaded crystals). New kit materials: `core:copper` (warm copper
sheen, roughness 0.4), `core:glass_pane` (pale aqua glass, `opacity` 0.2 since round 4 (was 0.32, read milky beside the target): see "Kit materials"), `core:leaf`
(mottled leaf green).

| kit (`assets/kit/<name>.glb`) | footprint | triangles | look |
|---|---|---|---|
| `core:greenhouse` | 6x5 | 574 | OPEN-TOP planter (2026-10-30, a grower: functional-buildings.md): grey stone knee wall, dark iron posts and rails, see-through glass walls (sill to eave), no roof and no modelled plants -- the farm zone's real crops grow on its cells; door gap on the west wall |
| `core:distillery` | 3x2 | 770 | a copper pot still on a stone firebox (glowing mouth), a swan-neck arm to a banded copper condenser and a spout into a cask, and a caged glowing crystal feeding the still, on an oak deck |
| `core:copper_tank` | 2x2 | 712 | a banded copper vessel with a dome and hatch on iron legs and a stone plinth, a brass-framed crystal sight glass on the front, a pipe up and over to the ground with a red valve wheel |
| `core:crystal_pylon` | 2x2 | 448 | a stepped stone and sandstone plinth, four brass struts with two brass rings, a tall six-sided crystal (light like `sculpture`) |
| `core:forge` | 2x2 | 418 | a stone hearth with an ember coal bed and mouth, a hood and chimney with iron bands, leather bellows, a quench tub and tongs (orange light) |
| `core:anvil` | 1x1 | 230 | a steel anvil with a horn on a stump, a hammer on the face |
| `core:bookshelf` | 1x1 | 632 | a 1.95 m oak case with four shelves of books in six bindings, a few leaning |
| `core:arcane_pedestal` | 1x1 | 190 | a sandstone column with a brass top and claws holding a glowing crystal orb (light) |
| `core:barrel` | 1x1 | 488 | two hooped oak barrels |
| `core:crate_stack` | 1x1 | 396 | three banded oak crates, one stacked |
| `core:potted_plant` (round 4) | 1x1 | 252 | a clay pot with a dark rim and five leafy cones. ⚑ 2026-11-03: unused; the `potted_plant` defs draw 2D flower sprites ([structures.md](structures.md) "Sprite visuals") |
| `core:log_stack` (round 4, def `log_pile`) | 1x1 | 825 | `core:log_pile`'s logs (an item model centred on its origin) moved into a structure cell |
| `core:open_shed` (round 4) | 3x2 | 934 | four oak posts and plates, a plank gable roof (ridge along x), a pale deck, a back half-wall, a workbench with a vice and saw, five logs at the east end; not walkable |
| `core:crystal_device` (round 4) | 2x2 | 566 | a grey stone housing with a gunmetal front panel and gauge, brass corner posts and trim, a caged six-sided crystal on top (light, night only) |

The defs (`core/data/structures/<name>.json`) are decorations / furniture with wood and stone costs (no frontier
items, so core stands alone). Gate: `core/tests/structures/river_town_models.test.lua`. Edit a kit's JSON and rebuild
it with `./bin/kit-build.sh core/data/kits/<name>.kit.json` (`--check` validates only).

## Mine entrance (2026-10-29)

`core:mine_entrance` (`assets/kit/mine_entrance.glb`, 1960 triangles) is the `mine_entrance` def's model
([extraction.md](extraction.md)). A plain kit, authored in its 1x1 cell with the door facing +z and its **back
against the rock at -z** (rotation 0's back cell): two leaning `core:oak_beam` posts on stone footings, a heavy cap
with knee braces, a pale nameboard, a three-plank hood, an iron-armed lantern (`core:lantern_glass`) and rails on
sleepers running out of the mouth. Dry-stone cheek walls (`core:grey_stone` / `core:soft_stone`) carry the adit
back to z = -0.98, into the rock cell, so a cliff whose face sits anywhere in its cell meets stone, never a gap. The
mouth is lined with the new **`core:tunnel_dark`** (near-black, roughness 1) and its back wall is only 0.24 m behind
the front (z 0.1): a cliff piece that bulges into the station's cell stays behind it instead of showing through
the opening. Rebuild with `./bin/kit-build.sh game/data/mods/core/data/kits/mine_entrance.kit.json` (build
`core/data/kit_materials/tunnel_dark.json` first on a fresh tree). Gate: `core/tests/mountains/extraction.test.lua` V1/V2.

⚑ **Reworked 2026-11-07 (1742 triangles)**, after the owner read it as "just a rock wall" at game zoom: from the game
camera (pitch ~50) the inner timber frame, the nameboard and a hood overhanging the posts left only a dark slit. The
inner posts, inner cap and nameboard are gone, so the dark mouth spans the full width between the front posts; the
hood stops at z 0.38 (it no longer overhangs the portal); and the `core:tunnel_dark` floor now runs out to the posts
(z 0.10..0.56) with the rails on it, so from above the opening reads as a dark way in. The back wall stays at z 0.1
for the cliff reason above. The worker who works the mine goes inside it ([interior-work.md](interior-work.md)).

⚑ **2026-11-08:** the cliff kit's walls carry stone ~0.5 cell past their face, so at z 0.1 the back wall still sat
behind the cliff and the rock showed in the mouth (owner). The fix is not in this model: the def's `cliff_opening`
keeps the cliff's walls and foot boulders off the entrance's cell ([mountains.md](mountains.md) "Cliff openings"),
and this adit's dark back wall and cheek walls are what show there. Same day (1702 triangles): the mouth still read as
light stone, because the `core:tunnel_dark` side liners sat INSIDE the stone cheek walls and the recess was 0.36 deep.
Now the liners stand in front of the cheeks' inner faces (x 0.215 / 0.785), and the back wall moved to z -0.25, in front
of the rock cap's skirt, which hangs 0.35 inside the cliff. Sides, roof, back and floor of a 0.71-deep recess are all
`tunnel_dark`, and the plank sleeper that lay inside the mouth is gone, so at play zoom the opening is a dark hole
framed by the timber.

## Settlement looks (2026-11-01)

The far terrain draws every settlement, the colony's own included, as a small kit model ([atlas.md](atlas.md)
"Settlement looks"): `core:settlement_town` (3392 triangles since the 2026-11-19 model pass), `core:settlement_hamlet` (1657) and
`core:settlement_keep` (2290), point props centred on the origin about 27 m across, each one GLB in `assets/kit/`.
They use three kit materials added for them: `core:roof_tile` (terracotta), `core:roof_slate` (blue-grey) and
`core:faction_paint` (near white: the far renderer multiplies this layer by the site's faction colour). Restyle a look
by editing its kit and rebuilding, or register your own kit's GLB as a new look.

## Vehicles (trader vehicles, 2026-11-03)

Three steampunk trader vehicles are assembled from 36 kit pieces in the `Vehicles` category (cream
`core:cream_panel` painted panels, `core:warm_iron` banding (a brown-black iron, vehicles only), `core:brass` trim,
`core:crystal` aether windows, oak decks, `core:canvas` for the airship envelope, tarps and canopies, `core:tinted_glass`
windows; tyres use `core:rubber`). Every vehicle runs along **+X, nose / bow / cab forward**, so
each is also a modular kit (see "Modular kits"): `start` is the stern, `middle` one repeatable bay, `end` the nose.
`base` is the assembled run: two bays for the airship and crawler (`KitBash.modular_run(kit, 2)`), one for the
steamboat (its `end` carries the engine bay, pilothouse and bow, so one cargo bay gives the concept's layout).

**Rebuilt against the concept sheets 2026-11-05** (`docs/art/2026-11-05-vehicles/`: the sheets, before/after
comparison PNGs made with `bin/kit-compare.sh <kit> <concept.png>`): the airship's envelope is pillowed between four
iron bands (2 bays + the nose collar), with an elliptical nose and curved tail cone capped in brass and iron, swept
brass fins framed in iron, a solid gondola (cream hull, iron keel and frame posts, brass rails), a raked-windscreen cab
with headlamps, and two tractor-prop nacelles on an outrigger beam at the engine stern; the steamboat is a chunky
chamfered hull with a pointed bow and round stern, side paddle wheels (eight broad brass blades on an iron disc) under
iron guards amidships, a big banded boiler with the funnel on top, a pilothouse forward and a canvas canopy over the
cargo; the crawler is a cab-over six-wheeler on big tyres (radius 0.72 m) with iron fender arches, a crate bay with
the folded awning behind the cab, a canvas bay, and an upright aether pod on the rear cap.

**Pass 2, 2026-11-06** (`docs/art/2026-11-05-vehicles/pass2_*.jpg`, plus `pass2_game_camera.jpg`, a Godot shot at the
colony's 3/4 camera): the bands are chunky raised iron rings (0.5 m wide, 0.16 m proud) with a brass rivet lip on each
edge; the iron is the warm brown-black `core:warm_iron` instead of the blue-black `core:dark_iron`; the cream panels
are warmer; the envelope, tarp and canopy use the plain `core:canvas`; the windows are the bluer `core:tinted_glass`;
the struts, nose cap, fin edges, propeller blades, paddle blades, funnel bands, hull straps and gunwales are bolder;
the crawler's cab has a deeper raked windscreen, a bigger grille and round headlamps, wider tyres and a heavier roof
rack. Budget: airship 3990 of 4000 (the start / middle / end outputs are under it too), so a change that adds
triangles to the airship must remove some.

| kit | base | start / middle / end | spin nodes |
|---|---|---|---|
| `core:trader_airship` (15.9 m long incl. fins, 6.3 m tall, 5.4 m across the props) | 3990 tris | 1068 / 842 / 1388 | `propeller_l`, `propeller_r` |
| `core:river_steamboat` (13.8 m incl. rudder, 5.6 m across the paddles) | 3116 | 800 / 564 / 1834 | `paddle_l`, `paddle_r` |
| `core:merchant_crawler` (9.2 m, 3.5 m tall, six wheels) | 3200 | 424 / 752 / 1126 | `front_wheel_l/r`, `bay_<n>_wheel_l/r` |

The crawler has more variants: `shop` and `shop_open` (both bays carry a shop cassette instead of the canvas cover
and the crates, awnings folded or open on poles), and `middle_shop` / `middle_shop_open` (one shop bay, for a modular shop run).

**The pieces** (`core/data/kit_pieces/<id>.json`; labels name the sheet code). Bays and decks take a `length` param
and their sockets follow it; spinning parts take a `node` param (give each copy its own name).

| airship | steamboat | crawler |
|---|---|---|
| A01 `airship_envelope_nose` (`radius`, `collar`) | B01 `steamboat_bow` | C01 `crawler_cab` |
| A02 `airship_envelope_bay` (`length`, `radius`) | B02 `steamboat_hull_bay` (`length`, `width`) | C02 `crawler_cargo_chassis` (`length`, `width`) |
| A03 `airship_envelope_tail` (`radius`) | B03 `steamboat_stern` | C03 `crawler_rear_cap` |
| A04 `airship_cockpit_prow` | B04 `steamboat_pilothouse` | C04 `crawler_axle` (`track`) |
| A05 `airship_cargo_deck` (`length`, `width`, `depth`) | B05 `steamboat_paddle_wheel` (`radius`, `width`, `node`) | C05 `crawler_wheel` (`radius`, `width`, `node`) |
| A06 `airship_engine_stern` (`span`) | B06 `steamboat_wheel_bracket` (`radius`) | C06 `crawler_steam_pod` |
| A07 `airship_strut` (`height`) | B07 `steamboat_steam_pod` | C07 `crawler_cargo_cover` (`length`, `width`, `height`) |
| A08 `airship_nacelle` (`node`) | B08 `steamboat_funnel` (`radius`, `height`) | C08 `crawler_shop_cassette` (`length`, `width`, `height`) |
| A09 `airship_tail_fin` (`offset`, `height`) | B09 `steamboat_rudder` | C09 `crawler_awning` (`length`, `depth`, `angle`) |
| A10 `airship_rail` (`length`, `height`) | B10 `steamboat_canopy` (`length`, `width`, `height`) | C10 `crawler_crate` (`size`) |
| A11 `airship_steam_pod` | B11 `steamboat_rail` (`length`, `height`) | C11 `crawler_side_panel` (`length`, `height`) |
| A12 `airship_crate` (`size`) | B12 `steamboat_crate` (`size`) | C12 `crawler_roof_rack` (`length`, `width`) |

**Mirroring.** KitBash has no reflection, so a mirrored copy is placed with a rotation the piece is built to allow:
the nacelle is round about its own axis and hangs from the engine stern's outrigger beam, so both sides are the same
piece at +Z and -Z; the paddle wheel and crawler wheel are symmetric in Z and are placed twice; the wheel bracket faces the
hull along -Z, so the other side takes `rot [0,180,0]`; the four tail fins are one fin at `rot [90k,0,0]` about the
envelope axis.

**Assemble your own vehicle.** Lay sections out along +X, a bay's parts at `x = start_length + k * step`. Put the
assembled run in `parts`, then give `start` / `middle` / `end` variants that `remove` every other section and `set`
each kept part's `at` back to x = 0 (the shipped kits do exactly this), and a `modular` block naming them. Swap a bay's
cargo with a variant (`remove` the cover, `add` a cassette). Build with `./bin/kit-build.sh <kit>` (build
`core/data/kit_materials/cream_panel.json` and `rubber.json` first on a fresh tree) and keep each output under the
4000-triangle budget: a 16-sided cylinder costs about 60 triangles, a bevelled box 44, a plain box 12. Gate:
`core/tests/kitbash/kit_vehicles.test.lua`. The `base` outputs are the world traffic models (`AtlasVehicles`, [atlas.md](atlas.md)) and the visiting traders' parked vehicles ([trade.md](trade.md)).

### Z-fighting (2026-11-06)

Owner 2026-11-06, the moored steamboat: *"looks like there's some z-fighting on the boat"*. Two parts whose faces lie in
the same plane, face the same way and overlap flicker (the depth test cannot pick one). `./bin/check-vehicle-zfight.sh
[file.glb ...]` (`bin/lib/glb_coplanar.py`, no Godot) lists every such pair group in a built GLB -- plane, the two
materials, the overlap area, a point on it -- and marks `FAIL` a visible one of 0.01 m^2 or more ("hidden" when a
point just in front of it lies inside another solid; a parity test, so overlapping solids can fool it). Default: core's
three trader vehicles. Fix it in the kit data, never the GLB: inset one face a millimetre or two (a cylinder 0.002
lower and shorter, a box 0.004 thinner), stagger a fan of identical parts (the paddle blades' depths step 0.003), or
butt end pieces instead of overlapping them (`steamboat_rail` caps), then rebuild with `./bin/kit-build.sh`.
Fixed on the steamboat: the stern's deck / gunwale / hull cylinders against the hull bays' boxes (6.6, 7.6, 6.7 and
2.8 m^2), the pilothouse's two window boxes (2.9), the paddle blades (2.1 a wheel side) and the crates' top rims (0.5).
⚠ Not yet clean: the gate still lists smaller visible pairs on the steamboat (rail joints, crate bands, bow trim:
0.01-0.26 m^2, several likely hidden) and the crawler and airship kits (the airship's deck undersides at y 0, 26 m^2,
are seen only from below).

## Camp props (bandit camp, 2026-11-15)

Owner 2026-11-15: the bandit camp was a plain plank square with bedrolls; *"we can use kitbash editor to make WAY better
and more convincing bandit camp"*. Nine core structures (category `Camp` in the Kits tab) draw these kits, each authored
inside its footprint, front facing +z, in the house style (chunky shapes, `smooth` logs, few parts). They use one new
kit material, **`core:canvas_worn`** (drab khaki canvas with broad dirt stains; `core:canvas` read as clean cardboard at
game zoom), and two new pieces: **`core:sharpened_stake`** (a 7-sided `smooth` shaft in the referencing material plus a
`core:pale_wood` whittled point; params `height`, `radius`, `tip`; sockets `base`, `tip`) and **`core:stake_row`** (two
stakes 0.2 m apart along +X from x 0 to 0.5, varied heights and leans, lashed with two `core:rope` bands; params
`height`, `radius`).

| def | kit (`assets/kit/<name>.glb`) | footprint | triangles | look |
|---|---|---|---|---|
| `bandit_tent` | `core:bandit_tent` | 2x3 | 428 | A-frame of two `core:wedge` halves (1.5 m, ridge along z), dark door with two flaps folded open, ridge pole and end poles, guy ropes to pegs, hem pegs, olive and linen patches, a red ridge strip, a bedroll at the door |
| `bandit_tent_bell` | `core:bandit_tent_bell` | 3x3 | 516 | a 16-sided wall and cone roof (2.4 m), red band at the eave, pole and pennant on top, dark door and tied flap, four guy ropes, a crate |
| `bandit_lean_to` | `core:bandit_lean_to` | 2x2 | 464 | forked uprights and a ridge log at the open +z side, rafters to the ground at the back, a canvas tarp with brush poles over it, a closed east side, a bedroll, a rolled blanket and a sack |
| `bandit_banner` | `core:bandit_banner` | 1x1 | 364 | a 3 m dark pole with an iron finial set in a stone cairn, a crossbar, a swallow-tailed `core:wool_black` banner whose sleeve, top band and crossed-blades sigil are `core:faction_paint` (the owner's colour, "Faction paint"; model pass B7), the band and sigil edged in `core:linen` so a black paint still reads |
| `loot_pile` | `core:loot_pile` | 1x1 | 436 | an iron-banded chest with its lid thrown open over coin, a brass coin heap and stacks, two sacks, a sword, a goblet |
| `weapon_rack` | `core:weapon_rack` | 2x1 | 591 | an A-frame rack, three spears leaning on the top bar, two swords point down, a round shield with an iron rim, boss and red stripe |
| `stew_pot` | `core:stew_pot` | 1x1 | 826 | a stone fire ring, ash, crossed logs and embers, a lashed tripod, a cast-iron pot on a chain (the def adds `core:campfire_flame` and `core:campfire_smoke`) |
| `palisade` | `core:palisade_stakes` (`palisade_stakes_{straight,end,corner,t,cross,gate}.glb`) | 1x1 | 298 / 166 / 306 / 438 / 570 | a connected family like the fence: the template `core:palisade` is the fence's shape with a stake at the centre and a `core:stake_row` per arm, and the fence's `connections` table. Params `stake` (material, `core:bark`), `height` (1.9), `radius` (0.085) |
| `palisade_gate` | `core:palisade_stakes` (`gate`) | 1x1 | 148 | the gate gap: two tall stakes at x 0.13 / 0.87 with rope lashings, a lintel log and a red rag; walkable, `ports` 10, `orient` auto like `wood_gate` |

**Not player-built.** Every camp def sets **`player_build = false`** (the field ancient roads use, [roads.md](roads.md)
"Ancient roads"): orders.lua registers no `build_<id>` order, so the Build menu, `designate` and blueprints never offer
them, and `StructureFunction.buildable` is false. A site piece places them directly. A mod that wants a buildable tent
overrides the def with `player_build = true` (and a research `unlocks` entry to earn it). ⚠ `BlueprintFormat`'s
validator and `blueprint_capture` require a build order (`missing buildable content: <id>`), so a blueprint naming camp
props does not validate as-is: a site blueprint reader must skip that check. Gate:
`core/tests/structures/camp_props.test.lua`.

**Banner colour.** The banner is a fixed `core:wool_red`. A per-faction tint exists only in the far renderer (the
`core:faction_paint` layer of the settlement looks, "Settlement looks" above); colony structures have no per-instance
tint, so a faction banner is one more kit output in another wool (a `variants` entry that `set`s the cloth material) and
one more def. ⚠ OWNER DID NOT RULE the colours or the shapes.

**The agent recipe** (no window): the kits were written as JSON by a short scratch script, then for each file
`./bin/kit-build.sh game/data/mods/core/data/kit_materials/canvas_worn.json` (the material first),
`./bin/kit-build.sh game/data/mods/core/data/kits/<name>.kit.json --check`, `./bin/kit-build.sh <same file>`
(`palisade.kit.json` rebuilds its instance `palisade_stakes`), and
`./bin/kit-compare.sh core:<kit>[@output] game/data/mods/core/assets/kit/campfire.glb out.png` to judge it beside the
campfire at one shared scale. Edit by hand or with the `kit.edit` ops ("Editing ops"), then rebuild. Sheets:
`docs/art/2026-11-15-bandit-camp/props.png`, `docs/art/fixes-2026-11-15/camp-props-*.png`.

## Crypt props (the first dungeon, 2026-11-15)

Frontier's crypt (plan trade-economy-p2 Task 4) is furnished by eight kits (category `Crypt`), each drawn by a frontier
structure def of the same id, `player_build = false` like the camp props, tag `crypt`. They live in **frontier**, not
core: the dungeon kind that uses them (`frontier:crypt`) is frontier's, so core stays theme-neutral; a mod that depends
on frontier can place them in its own rooms. Corner origin, front +z, as above. Three new kit materials:
**`frontier:crypt_stone`** (cool grey-green cut stone with moss blotches), **`frontier:bone`** (ivory with hairline
cracks) and **`frontier:urn_clay`** (terracotta); one new piece, **`frontier:iron_gate_leaf`** (six bars with spikes, three
rails, hinges and a brass lock; hinge at x = 0).

| def | footprint | triangles | look / behaviour |
|---|---|---|---|
| `crypt_sarcophagus` | 1x2 | 620 | a stone chest with corner posts and grey panels, its lid pushed ajar, a knight's effigy with a brass sword |
| `crypt_bone_pile` | 1x1 | 996 | three skulls, crossed long bones and ribs on a dust mound; walkable (path cost 2) |
| `crypt_brazier` | 1x1 | 510 | a stone plinth, an iron column and bowl, embers and emissive flame tongues; a `light` that is **always on** (`night_only` false: underground, a fire like the forge) with **no fuel or power** (no `power_draw`), plus `core:campfire_flame` |
| `crypt_iron_gate` | 1x1 | 548 | stone jambs, lintel and keystone; the leaf is the `door_leaf` node, so the gate is a **door** (`door` block, open 0.8 s) that swings like `wood_gate`; tags `gate` and `door`, and since 2026-11-21 `blocks_room` (shut, it hides the room behind it from sight and fog: [dungeons.md](dungeons.md#doors-2026-11-21)) with `edge_offset: false` (drawn centred in its cell) |
| `crypt_stairs_hatch` | 2x2 | 456 | a stone rim round a dark pit, three steps going down, two trapdoor leaves standing open; tag **`delve_stairs`** (the delve reads the TAG, never the id) |
| `crypt_pillar_cracked` | 1x1 | 232 | a column snapped at the top, its broken drum lying beside it |
| `crypt_urn_shelf` | 2x1 | 978 | a stone niche, two shelves of clay and brass urns, a skull, two urns on the floor |
| `crypt_trap_plate` | 1x1 | 242 | a flagstone with a brass inlay and spike holes, three spikes showing; tag **`delve_trap`** and a `trap { damage = 14 }` block (read by the delve's trap step; `status` optional) |

**Agent recipe** (no window), every command run for these files: `python3 gen_kits.py game/data/mods/frontier` (a
scratch script writing the JSON), then `./bin/kit-build.sh game/data/mods/frontier/data/kit_materials/<m>.json` for
`crypt_stone`, `bone`, `urn_clay`; for each kit `./bin/kit-build.sh game/data/mods/frontier/data/kits/<kit>.kit.json
--check` and the same without `--check`; `./bin/kit-compare.sh frontier:<kit> game/data/mods/core/assets/kit/campfire.glb
out.png`, the KIT rows cropped and tiled with ffmpeg. Judged in three rounds (`docs/art/2026-11-15-crypt/props-round1.png`
-> `props.png`): round 1's brazier read as a yellow table (a solid brass disc over the coals) and gained flame tongues;
the bone heap read as a cream rock and became bones on dust; the stairs' steps hid the pit. Gate:
`frontier/tests/crypt_props.test.lua`.

## Dungeon dressing (dungeon awe round 2, 2026-11-19)

Twelve frontier kits give each dungeon style its own vocabulary (structure defs of the same id, tag `delve`,
`player_build = false`; placed by the styles' `where` placements, docs/modding/dungeons.md "Placements"). Corner origin,
back = -z (the wall side of a `wall` prop), front +z. Existing kit materials only (`core:crystal` glows cyan,
`core:lantern_glass` is flame); no new layers.

| def | footprint | triangles | look / light |
|---|---|---|---|
| `crypt_candles` | 1x1 | 296 | a slab of six candles on a red cloth; small warm light (4.5 m) |
| `crypt_altar` | 2x1 | 1150 | carved altar, relief panel, runner, turned chalice and brass candlesticks (r3, `core:lathe`), skull; warm light (6 m) |
| `crypt_wall_sconce` | 1x1 | 212 | stone corbel and iron fire bowl, soot above; warm light (6.5 m) |
| `crypt_statue` | 1x1 | 1786 | r3: a winged mourner (turned robe, hood, bell sleeves, folded wings of lathe feathers) on a moulded plinth, hands on a sword planted point-down |
| `crypt_hearth` | 2x2 | 679 | a ring of stones round a log fire; big light (11 m), flame particles, warmth |
| `cavern_stalagmite` | 1x1 | 316 | five stone spires on a mound |
| `cavern_glow_mushrooms` | 1x1 | 696 | six glowcaps (crystal caps); breathing cyan light (pulse) |
| `vault_pipes` | 2x1 | 552 | three copper lines on brackets, valve wheel, gauge, a drop to the floor; steam puff |
| `vault_steam_vent` | 1x1 | 350 | iron grate over a glowing pit; walkable, steam particles, faint light |
| `vault_gears` | 2x1 | 1732 | a brass great gear on an A-frame and a copper pinion |
| `overgrown_roots` | 1x2 | 316 | roots bursting from the wall and sloping across the floor, moss |
| `overgrown_vines` | 1x1 | 1558 | a curtain of vines and leaves hanging from a mossy ledge |

`vault_engine` gained glowing glyphs (a broken rune ring on its plinth and rune marks on each face, `core:crystal`) and
its light a breath (`pulse` 0.25 / 3 s). **Agent recipe** (no window): a scratch generator wrote the JSON
(`docs/art/2026-11-19-dungeon-awe/round2/gen_awe_kits.py`), then for each kit `./bin/kit-build.sh
game/data/mods/frontier/data/kits/<kit>.kit.json` and `./bin/kit-compare.sh frontier:<kit>
game/data/mods/frontier/assets/kit/crypt_brazier.glb out.png` (kit row cropped and tiled). Round 1 of the look: the
statue read as a rocket (became a hooded figure with shoulders), the roots rose into the air (now slope down), a corner
cobweb vanished at game zoom (dropped).

**Round 3 (2026-11-19): sculpted silhouettes.** The most visible props were rebuilt with `core:lathe` by
`docs/art/2026-11-19-dungeon-awe/round3/gen_r3_kits.py`: `crypt_statue` (above), `crypt_column` / `crypt_column_brazier`
(a moulded base, a shaft with entasis, an echinus; 706 / 864 triangles), `crypt_throne` (1586: a gothic back with a pointed
gable, spired posts with gold finials, turned balusters, a skull crest under a crown), `crypt_altar`; and the new
`crypt_runner` (1x1, walkable, 60 triangles: one metre of red carpet, gold borders and lozenge; the throne hall lays it
with `where: "aisle"`). Judged in `bin/kit-compare.sh` sheets old over new (`round3/kits_*.jpg`); the wings were splayed
like a fan on the first build and are a closed wing now.

## Model pass: concept-matched rebuilds (2026-11-19)

Owner 2026-11-19: every kit model goes through a gauntlet against a Higgsfield concept, with better textures. The
pipeline, budgets, shared-file rules and batch list: [docs/art/2026-11-19-model-pass/pipeline.md](../art/2026-11-19-model-pass/pipeline.md).
The gauntlet sheet is `bin/kit-gauntlet.sh <mod:kit> <concept.jpg> <out.jpg> [--before=<rev|glb>] [--ppm=23]`:
concept over BEFORE (the kit's GLB at git `HEAD`) over AFTER (the working tree), plus a `game zoom` column at the
true on-screen size. It wraps `bin/kit-compare.sh`, which gained `KIT_COMPARE_BEFORE=<glb>` (a middle row) and
`KIT_COMPARE_GAME_PPM=<px per metre>` (the game-zoom column) and accepts a `.jpg` concept. It is a Blender dev tool like
kit-compare, not an editor operation (no editor MCP command).

New core kit materials (image materials from Higgsfield textures made tileable by
`docs/art/2026-11-19-model-pass/tools/make_tileable.py`, plus two recipes): `core:copper_riveted` (4x4 riveted copper
plates, 256 px/m), `core:iron_worn` (dark cast iron with rust wear), `core:brass_painted` (golden painted brass,
384 px/m), `core:vault_stone` (worn grey-brown blocks in running bond, 400 px/m), `core:red_paint` (worn red paint:
flywheels, valve wheels) and `core:pit_glow` (emission 1.1, deep red to orange: a glowing pit or firebox). Any mod's
kit may use them.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `frontier:vault_engine` | 1380 -> 3778 | riveted copper boiler (r 1.04) on iron saddles, brass bands, a bolted brass bezel round a faceted crystal porthole, a big steam dome with whistle, iron stacks with flared brass crowns (tops still at y 4.2, x 1 / 3, z 0.8: the def's steam), a red-spoked flywheel with a brass tyre, piston, gauges, chunky copper pipes, firebox; worn stone plinth with a broken rune ring |
| `core:copper_tank` | 712 -> 1256 | riveted copper body and lathe dome, brass bands and hatch (top 2.13: the def's steam at 2.15), sight glass, side pipe and a red valve wheel that is now **node `valve_wheel`** (the `copper_tank` def's `animate` named that node, which the old kit never had, so it never spun) |
| `core:crystal_pylon` | 448 -> 1396 | stone two-step pedestal with brass corner caps and cyan runes, four turned brass posts with finials, two brass rings, a six-sided bipyramid crystal (lathe) |
| `frontier:vault_pipes` | 552 -> 1346 | three riveted-copper pipes on iron brackets with clamps and brass flanges, a red valve wheel, a gauge, a drop into an iron junction box (pipes still run x 0..2) |
| `frontier:vault_gears` | 1732 -> 1222 | brass great gear (rim ring, 16 teeth, 6 spokes, bolted hub) on an iron A-frame, copper pinion, oil can |
| `frontier:vault_steam_vent` | 350 -> 694 | stone frame, round iron grate (16-box rim, 8 radial bars, boss) over a `core:pit_glow` pit, brass plates |

Generator: `docs/art/2026-11-19-model-pass/pilot/gen_vault.py` (writes canonical JSON; rebuild with `bin/kit-build.sh`).
Sheets: `docs/art/2026-11-19-model-pass/pilot/`.

**Powered defences (2026-11-22).** Two NEW 1x1 models through the same pipeline (concept, kit, gauntlet), each with
an `off` output (the glowing parts in `core:crystal_dim`) that its def names as `visual_unpowered`; no new kit
material ([defences.md](defences.md)):

| kit | tris | the model |
|---|---|---|
| `frontier:shield_pylon` | 1944 | grey stone base with brass corner caps and cyan runes, a brass column with two copper coil bands, four claws gripping a six-sided crystal (lathe), the emitter: a brass halo on three struts, three spokes, a lens at the hub; 2.29 m |
| `frontier:arc_turret` | 1614 | grey stone footing, an eight-sided flared iron base with brass bolts, a brass swivel ring, an iron housing on two brass trunnions, a barrel of six copper coils along +z with a crystal tip between two prongs (ends at z 0.985: inside the cell), a sight, a copper cable; 1.25 m |

Generator, concepts, sheets and rounds: `docs/art/2026-11-22-tech-defences/`.

**Peak-tech architecture (2026-11-23).** The future city's wall family against the peak-tech concepts
(`docs/art/2026-11-23-peak-tech/scene/concepts/arch_houses.jpg`, `arch_walls.jpg`); shipped materials only:

| kit | tris | the model |
|---|---|---|
| `core:brass_plaster_wall` | 142 straight | `core:wall` instance: cream limewash panels, painted-brass sill + cornice, dark iron post bands, pale stone footing; its `door` output (brass plate leaf) is `brass_door` |
| `core:brass_glass_wall` | 142 straight | `core:wall` instance: `core:glass_pane` (opacity 0.2) between thin brass mullions (mid post every cell) |
| `core:brass_stone_wall` | 142 straight | `core:wall` instance, 3.8 m tall, 0.36 thick: pale `core:sandstone_block` ashlar, dressed-stone pilasters, brass bands (the rampart) |
| `core:crystal_window` | 372 | plain kit: the townhouse wall's own run (`core:wall_arm`, flush with its neighbours) + an arched `core:crystal_soft` pane, brass jambs, half-ring arch, sill, mullion, transom, keystone and a crystal gem |

Generator and sheets: `docs/art/2026-11-23-peak-tech/houses/`.

**Recreation machines (2026-11-23, peak tech).** Three NEW models, each with an `off` output (the picture in
`core:tinted_glass`, the crystals dimmed) named as `visual_unpowered` ([recreation.md](recreation.md)); two new recipe
materials: `core:glow_picture` (emission 0.7, a sky-and-cloud picture) and `core:teal_paint` (worn teal paint):

| kit | tris | the model |
|---|---|---|
| `core:glow_screen` | 1992 | 2x1 walnut cabinet on turned legs, a brass-bezelled glowing picture, two brass speakers, an amber lamp strip with knobs and a gauge, a crown with a lit brass drum, a crystal cluster and two pipes; 2.2 m |
| `core:glow_megascreen` | 2222 | 4x2 plaza screen: a two-step grey stone plinth, two brass-banded copper pillars with crystal finials and speakers, a walnut frame with a 2.6 m picture, gold rules and studs, a pediment with a lit drum and a crystal cluster; 4.2 m |
| `core:arcade_cabinet` | 1420 | 1x1 teal clockwork cabinet with brass corner caps, a tilted deck (lever, three buttons), an amber picture, gear portholes, a marquee with a gear emblem, an amber crystal (node `crystal`, turned by the def while played) |

Generator, concepts and sheets: `docs/art/2026-11-23-peak-tech/` (`gen_recreation.py`, `built/`).

**The town's heart (2026-11-23, peak tech).** Two NEW models; one new recipe material, `core:broadcast_screen`
(emission 1.0, a dusk-sky glow). The reactor's hoops are rings of boxes, not lathes (a lathe's end caps fill a washer
into a solid disc); a hoop that turns declares its node on a 1 cm pin at its centre first, so the pivot is the centre:

| kit | tris | the model |
|---|---|---|
| `core:ley_reactor` | 2398 | 5x5 paved slab with four glowing rune runs, a stepped stone dais with a crystal band and brass socket, a floating six-sided ley crystal (node `crystal`), a flat brass equator hoop on two brass columns and two upright hoops (nodes `ring_b`, `ring_c`: the def turns them about y), four copper boilers with stacks (steam anchors y 2.02), a brass railing; 3.5 m |
| `core:broadcast_spire` | 2176 | 3x3 stone foot with an oak door, a two-stage dark-iron lattice (X braces, brass bands), a 2.6 m glowing screen in a brass frame on the front, three brass horns, four lanterns, a crown with three crystal dishes and a brass mast with a crystal tip; 11.9 m |

Generator and sheets: `docs/art/2026-11-23-peak-tech/` (`gen_peak_heart.py`, `built/`).

**B4 workstations (2026-11-19).** New core kit materials: `core:workshop_oak` (painted honey-oak grain without plank
seams; seams are geometry) and `core:workshop_walnut` (the same texture tinted brown), `core:workshop_stone` (painted
dressed stone with mortar courses) and `core:workshop_panel` (riveted khaki-brass plates). Kit UVs are part-local box
projections, so a box laid on its side (`rot` z 90) turns the grain upright: the stumps are rings of such staves.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:workbench` | 1518 -> 2360 | chunky legs and feet, four top boards, iron corner straps, tool board with saw, hammer, chisels and mallet, bench vice, plane |
| `core:crafting_table` | 1188 -> 1650 | walnut framed cabinet with brass corners, iron furnace door with an ember grille, pale oak top, leather mat, brass vice, crystal in a brass claw |
| `core:forge` | 418 -> 1766 | dressed-stone hearth and tapered chimney, glowing coal heap, iron hood, leather bellows, banded quench trough |
| `core:anvil` | 230 -> 1730 | horn anvil (lathe horn, heel, face plate) on a banded stave stump, hammer |
| `core:stove` | 1546 -> 1652 | the round drum kept; brass bands and trim, riveted cream enamel panels, bigger firebox (smoke anchor unchanged) |
| `core:stew_pot` | 826 -> 1306 | field-stone ring, crossed logs, embers, branch tripod with rope lashing, chain, round-bellied cauldron |
| `core:distillery` | 770 -> 2460 | stone furnace round a hammered copper pot, swan neck, chunky banded copper column with the crystal (node `crystal`) on top, tap, bucket, gauge |
| `core:butcher_spot` | 448 -> 1584 | banded stave stump with end-grain rings, cleaver, bucket |
| `core:dewcrock_cooler` | 868 -> 1908 | oak frame, slatted deck, three banded crocks, copper fin radiator, tank and drip pipe |
| `core:research_desk` | 2246 -> 2464 | the 10-31 layout kept; cream panel top, brass trims, bigger armillaries round the `orb`, books, quill, stool |
| `core:greenhouse` | 574 -> 2038 | stone base walls with caps, iron frames with a transom, glass, finials; open top over the farm zone |
| `core:open_shed` | 934 -> 2132 | posts on stone pads, braces, rafters, seven shingle courses, plank floor, hanging saw, rope and lantern, sawhorse, chopping log |
| `frontier:fabricator` | 1906 -> 2492 | riveted panel body, drum housing, cyan bed, gantry with a finned head, fluid tank, raised control panel and gauge post |
| `frontier:lab_bench` | 1112 -> 2196 | walnut counter on iron legs, back shelf of glowing flasks, burner and retort, shelf jars |
| `frontier:enchanting_table` | 758 -> 1754 | arched walnut table, stone rune inlay, spellbook on a turned lectern, crystal pedestal, candles |
| `frontier:biochamber` | 688 -> 2274 | tall glass fluid column between riveted brass rings, dome and valve wheel, pump drum with gauge, hose |
| `frontier:biolab` | 3736 -> 3870 | the 10-31 layout kept; riveted deck with an ochre band, railings, striped awning, desk with bell jar and microscope, planters, lamp post |
| `frontier:specimen_shelf` | 1192 -> 1306 | walnut cabinet, glowing jars with specimens, skull, book |

Every `_off` twin still builds and swaps every glowing part. Generators: `docs/art/2026-11-19-model-pass/B4/gen_b4_*.py`
(shared helpers `kitlib.py`); sheets, notes and in-game captures in `docs/art/2026-11-19-model-pass/B4/`.

**B1 colony walls, doors, floors, fences, paving** (generator `docs/art/2026-11-19-model-pass/B1/gen_b1.py`, which
writes the pieces, the `core:wall` / `core:fence` template params and the instance kits; sheets, rounds and the
preview composer in `B1/`). New core image materials: `core:oak_boards` (vertical honey-oak boards with butt joints,
512 px/m: the wall infill, door leaves, the gate leaf and the wood floor, one texture), `core:limewash_plaster`
(cream lime plaster with chipped brick patches, 256 px/m), `core:stone_tile_painted` (2 x 2 worn stone tiles per
metre, 512 px/m), `core:flagstone_painted` (fitted warm flagstones, 512 px/m). Reused: B2's `core:oak_painted` /
`core:oak_dark_painted` (frames, posts, stakes, pillar), B5's `core:quarry_stone` (footings). ⚠ Stuff slots moved with
the faces they recolour: `wood_wall` / `wood_door` and `wood_floor` -> `core:oak_boards`, `stone_paving` ->
`core:flagstone_painted`, `wood_fence` -> `core:oak_painted` (posts and rails: a stone fence is all stone),
`wood_pillar` -> `core:oak_dark_painted`. Detail went into textures, so every family got lighter.

| kit | tris before -> after (all outputs) | the rebuild |
|---|---|---|
| `core:wood_wall` (`core:wall`) | 30974 -> 8622 (straight 352 -> 222, corner 748 -> 254) | stone footing course, sill, one `core:oak_boards` infill slab, a 0.24 top beam, frame-flush posts on stone plinths with wide caps and two iron bands, knee braces beside every post (`mid_post` + `braces` on), a lintelled door with strap hinges |
| `core:plaster_wall` | 13078 -> 7254 | the same frame in `core:oak_dark_painted`, `core:limewash_plaster` infill, no braces |
| `core:wood_floor` / `core:tile_floor` | 44 -> 44 | texture only: `core:oak_boards` / `core:stone_tile_painted` |
| `core:stone_paving` (`core:edged_floor`) | 9152 -> 3392 | `core:flagstone_painted` slab; seven smooth-shaded kerb stones a side instead of six bevelled |
| `core:dirt_road_edge` | 8448 -> 2688 | chunkier roadside stones (`edge_height` 0.11, `edge_depth` 0.21) |
| `core:wood_fence` (`core:fence`) | 1886 -> 742 | warm oak posts with pyramid caps, flat 0.13 board rails, a boarded gate leaf with a Z-brace, strap hinges and latch |
| `core:palisade_stakes` (`core:palisade`) | 1926 -> 1470 | three thick warm-bark stakes per half cell (r 0.105, varied height and lean), thick rope bands |
| `core:wood_pillar` | 256 -> 200 | stone footing block, chamfered dark-oak shaft, two iron bands, a capital with a corbel bar and two knee brackets, a top plate (still 2.5 m) |

`core:crystal_floor` (the owner's painted tiles) is untouched.

**B2 colony furniture** (generator `docs/art/2026-11-19-model-pass/B2/gen_b2.py` + `gen_b2_more.py`, sheets and
rounds in `B2/`). New core image materials: `core:oak_painted` (honey oak grain with knots, 800 px/m),
`core:oak_dark_painted` (the same grain, warm dark oak), `core:quilt_red` (a quilted red blanket, 4x4 puffs per tile,
400 px/m), `core:iron_rust_painted` (warm dark iron with rust patches, 400 px/m). The `core:bed` template's defaults
are now `frame` iron_rust_painted, `panel` oak_painted, `sheet` canvas; `core:red_bed` passes `blanket: core:quilt_red`.
Anchors kept: bed head (0.5, 0.47, 0.32), seats 0.46, table top 0.7126 in all six outputs, lamp light 0.45, bedroll head.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:bed` (`red_bed`, `black_bed`) | 1076 -> 1302 | chunky iron posts with caps and brass balls, planked oak headboard and footboard in riveted iron rails, cream mattress and pillow, quilt with a turned-down sheet draping the sides |
| `core:dining_table` | 1068 -> 1476 | oak planks in a dark oak rim, iron corner caps with brass plates, turned iron legs with brass collars; the five join variants are generated from the open sides (planks and rims run to the open edge) |
| `core:wood_chair` | 704 -> 1239 | chunky iron frame, three thick oak seat planks (grain along them), two slats and a crested rail with a brass gear |
| `core:bench` | 1068 -> 1488 | scrolled iron end frames with gear braces and arm scrolls, chunky oak slats |
| `core:stool` | 408 -> 712 | splayed oak legs, iron cross rungs, iron-banded seat, domed leather cushion with brass tacks |
| `core:dresser` | 904 -> 1364 | deeper oak body, 2x3 drawers with brass pulls and keyhole plates, iron straps and feet, framed picture and candle |
| `core:wardrobe` | 690 -> 864 | warm dark oak, plinth, cornice and crown, pillowed raised panels, long brass handles, iron strap hinges |
| `core:nightstand` | 518 -> 674 | drawer and planked door, thick top, iron straps, a book and a candle |
| `core:bookshelf` | 632 -> 1146 | dark oak case with cornice and brass trims, five rows of books with gilt bands, crystal, candle, scroll |
| `core:table_lamp` | 478 -> 574 | stepped brass base, amber glass in iron posts, brass-trimmed roof, tall iron carrying loop |
| `core:counter` | 500 -> 732 | oak cabinet on a dark plinth, drawer and panelled doors, iron straps, cutting board, knife, bowl |
| `core:chest` | 576 -> 828 | oak plank courses, rounded box lid, riveted iron bands, corner caps, side handles, brass lock and hasp |
| `core:safe` | 760 -> 1342 | riveted `iron_worn` body, brass-framed door, big dial, spoked wheel handle, hinges |
| `core:sleeping_spot` | 298 -> 394 | olive mat with piping, strapped blanket roll, folded cream blanket |
| `core:potted_plant` | 252 -> 956 | terracotta pot with a painted band, broad lathe-blade leaves |

**B5 storage, stockpile items, resources** (generators `docs/art/2026-11-19-model-pass/B5/gen_b5.py` (items, nature)
and `gen_b5_storage.py` (structures), helpers `b5kit.py`; sheets, rounds and credits in `B5/notes.md`). New core image
materials: `core:painted_oak` (honey oak boards whose seams run vertically on side faces: crate planks, barrel staves,
1024 px/m), `core:quarry_stone` (warm chiselled stone, 640 px/m), `core:forged_steel` (hammered blue-grey steel with
bronze glints, 768 px/m), `core:painted_bark` (umber bark plates, 640 px/m). ⚠ Kit UVs are box-projected in world space
after a part's rotation, so turn a texture (not the part) to change which way its seams run. The showcase stockpile
assets (`showcase:log_pile`, `stone_blocks`, `ingot_stack`, `ore_crate`) map every new surface to a
`showcase:item_<material>` on the item shader (`B5/item_maps.py` keeps them complete); the cactus and berry art map
their new flower / calyx slots to frontier fruit materials.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:barrel` | 488 -> 964 | two bulging painted-oak barrels on chocks, recessed planked lids, three thick iron hoops, brass rivets and bung, a copper tap and a rope loop on the front one |
| `core:crate_stack` | 396 -> 984 | three cubic oak crates (two side by side, one turned on top) with dark batten frames, diagonal braces on two faces, iron corner brackets, a stencilled cog, rope handles |
| `core:log_pile` | 770 -> 906 | five painted-bark logs 3-over-2 lying front to back, pale end grain with a ring and heart toward the camera, a branch stub, olive moss, chips |
| `core:log_stack` | 825 -> 970 | the same logs held by four split-oak stakes, a rope band over the middle |
| `core:ore_crate` | 934 -> 984 | an open oak crate (horizontal planks, iron posts and caps, brass rivets, rope handles) heaped above the rim with stone and teal crystals, a fallen shard |
| `core:ingot_stack` | 430 -> 476 | forged-steel bars with a chamfered top step in a 3 / 2 / 1 criss-cross, a stamped mark on each top |
| `core:stone_blocks` | 396 -> 616 | four chiselled quarry-stone blocks (one leaning, one on top) with chipped edges, pebbles |
| `core:loot_pile` | 436 -> 986 | an oak chest with brass caps and lock, lid thrown open on a hinge, coin and a red cloth inside; a tied leather sack, a clay jug, a coin spill, a goblet, a rope coil |
| `frontier:supply_depot` | 3964 -> 3964 | texture pass (the layout matches its concept): vented crates -> painted oak, iron -> `core:iron_worn`, brass -> `core:brass_painted` |
| `frontier:apple` | 188 -> 244 | a lathe apple wider at the top with dimples, a blush patch, stem and a flat leaf |
| `frontier:berry_cluster` | 312 -> 320 | six round berries of mixed size, glossy highlights, a twig and two leaves |
| `frontier:cactus` | 276 -> 850 | a ribbed saguaro with a domed crown, a low left and a higher right arm on elbows, two flowers |

**B3 lighting, power and arcane** (generators `docs/art/2026-11-19-model-pass/B3/gen_b3_light.py` and
`gen_b3_arcane.py` on `B3/kitlib.py`; sheets, rounds and credits in `B3/`). New core image materials:
`core:iron_painted` (warm dark painted iron, 384 px/m), `core:cobble_warm` (warm cobble pavers with moss, ~5 a metre,
512 px/m), `core:sandstone_painted` (orange-tan sandstone, 256 px/m), `core:stone_painted` (weathered warm grey stone,
no joints, 256 px/m). Every light anchor is where it was: the lamp post's `column` / `head` parts and `head.base`
particles, the torch's `flame` socket, the crystal device's `crystal` and the pedestal's `orb` nodes.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:standing_lantern` | 574 -> 1708 | four-pane amber lantern (glass centre 1.6) in thick brass frames, scroll arms, double brass collar, bell foot on a `core:cobble_warm` pad, ring handle |
| `core:lamp_post` (`core:lamp_column`, `core:lantern_head` pieces) | 616 -> 1954 | stepped iron base with brass band, three double collars, curled scrolls, open brass cage with knobbed posts round a big cyan crystal (~2.0), brass roof, finial; cobble footing. The pieces keep their sockets (1.77, 0.64) |
| `core:torch` | 516 -> 1956 | `core:workshop_oak` post with iron and brass bands, iron straps, wide bowl with a brass rim ring, four hooked prongs, logs on coals, four-block stone plinth |
| `core:campfire` | 932 -> 1488 | eleven big stones, grey ash with coals, a five-log cone, forked iron stakes and a spit |
| `core:solar_array` | 3456 -> 3456 | owner-approved shape: texture pass only (`core:iron_painted`, `core:brass_painted`) |
| `core:battery_box` | 792 -> 2182 | riveted iron chest, brass corner posts, flanged terminals on ceramic insulators (one cyan crystal), ridged copper hose, gauge, four-cell charge window, handles |
| `core:crystal_device` | 570 -> 2482 | big iron housing, round banded brass pillars rising into four tube arches and a crown, inset riveted panel, copper pipes |
| `core:arcane_pedestal` | 190 -> 1770 | carved sandstone plinth with leaf panels, octagonal shaft with a rune, lotus capital, brass rim with lugs and four horns round the orb |
| `core:crystal_fountain` | 1014 -> 2358 | capped stone basin, chamfered sandstone plinth with brass corners and three arcing spouts, stout `core:crystal_soft` obelisk, oak posts with clamps, shards |
| `core:realm_beacon` | 1984 -> 3838 | stepped three-tier pyramid, cyan channel with a brass rim, six tapered pylons with domes and eyes, riveted hub with crescent horns |
| `core:sculpture` | 1230 -> 2422 | a kneeling hooded sage holding the crystal forward, two-step block plinth with brass plates |

**B6 dungeon crypt** (generator `docs/art/2026-11-19-model-pass/B6/gen_b6.py`, which also writes the gate leaf piece
`frontier:iron_gate_leaf`; sheets, rounds and credits in `B6/notes.md`). New core image materials: `core:crypt_block`
(lavender-grey painted crypt blocks, 400 px/m), `core:bronze_verdigris` (worn gold-ochre bronze with teal patina,
640 px/m), `core:crypt_relief` (a carved vine scroll, 1024 px/m: a vine every 0.5 m centred on kit x or z = 0.25 mod
0.5) and `core:crimson_runner` (the 0.8 m crimson runner with gold borders and a medallion, painted on kit x 0.1..0.9
of every metre at 512 px/m, plain crimson either side; the banner, the throne carpet and the crypt runner use it).
⚠ UVs are box-projected from kit-space positions, so a patterned material lands centred only where the part sits on
the pattern's grid (runner parts centred on x = 0.5 mod 1). Light and particle anchors unchanged; the dungeon-awe r3
kits (statue, throne, altar, columns) keep their shapes (the generator retextures them from git `2976d32b0`), except
the throne's dais: three 0.26 m tiers (was 0.16) with gold-edged treads and riser niches, and skulls on the armrests.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `frontier:crypt_brazier` | 510 -> 1842 | carved round base, iron claw-foot tripod, bronze knot, deep bronze bowl with rolled rim and curled tabs, coal mound, orange tongues round a yellow core |
| `frontier:crypt_wall_sconce` | 212 -> 1140 | stone shield plate with a fleur, bronze bracket, S-arm and scroll, iron cage cup with crenellations, drip ring |
| `frontier:crypt_pillar_cracked` | 232 -> 914 | die with recessed rosette panels, torus, fluted staves stepping down to a jagged slanted break, fallen drum, rubble, moss |
| `frontier:crypt_bone_pile` | 996 -> 986 | pavers, two skulls, ribcage, crossed long bones, a hand, a bronze helmet |
| `frontier:crypt_urn_shelf` | 978 -> 1792 | carved uprights with vine relief, capitals, three shelves of terracotta and green-glazed urns, skull, bronze bowl, floor urns, cobweb |
| `frontier:crypt_sarcophagus` | 620 -> 1540 | stepped plinth, five-arch arcades, relief ends, raised lid with corner bosses, bronze sword relief |
| `frontier:crypt_iron_gate` | 548 -> 1500 | jambs with recessed panels, imposts, lintel and fleur keystone, spandrels; leaf with spear tips, three rails, scrolls, ring (hinge node unchanged) |
| `frontier:crypt_stairs_hatch` | 456 -> 1414 | carved frame with quatrefoils, capped posts, steps fading into the dark, oak leaves open flat with strap hinges |
| `frontier:crypt_trap_plate` | 242 -> 704 | block slab, riveted bronze frame, eight spike holes, bronze rune disc |
| `frontier:crypt_banner` | 140 -> 622 | arched stone foot, iron pole, gold spear and balls, folded crimson banner with a swallowtail and tassels |
| `frontier:crypt_candles` | 296 -> 980 | arched ledge, crimson cloth with a gold hem, seven dripping candles with wax pools, bronze dish |
| `frontier:crypt_hearth` | 679 -> 1624 | rough stone ring, ash, embers, logs, iron tripod with chain and pot, spare logs |
| `frontier:crypt_runner` | 60 -> 12 | one slab of `core:crimson_runner` |
| `frontier:crypt_statue` | 1786 -> 1922 | r3 figure in pale limestone (`core:kerb_stone`), block pedestal with a carved band, robe moss |
| `frontier:crypt_throne` | 1586 -> 2510 | block stone, taller gold-edged dais with niches, the runner on every tread and riser, armrest skulls, embroidered cushion and back cloth |
| `frontier:crypt_altar` | 1150 -> 1266 | block stone, vine relief, gold candlesticks, cloth drops at the ends with gold hems |
| `frontier:crypt_column` / `crypt_column_brazier` | 706 / 864 -> 748 / 1024 | block stone; the brazier gains a bronze band, coals and orange tongues |

**B7 camps, outposts, market** (generators `docs/art/2026-11-19-model-pass/B7/gen_b7_camp.py` and `gen_b7_build.py`,
helpers `kitlib.py` + `b7lib.py`, which place boxes by centre and run cylinders/boxes/lathes between two points through
the YXZ rotation; sheets, rounds and credits in `B7/notes.md`). One new core image material: `core:camp_canvas`
(painted ochre-tan tent canvas with stitched seams, 256 px/m), used by both tents and the lean-to. The banner's
`core:faction_paint` slot moved from the cloth to the sleeve, band and sigil (see "Faction paint"). Light anchor
unchanged (`mine_entrance` lantern glass at 0.9, 1.37, 0.66); `market_stall` keeps `variants.striped` (its scallops
stripe too); footprints unchanged.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:bandit_banner` | 364 -> 788 | cairn of rounded painted stones with grass tufts, walnut pole, flat iron spearhead, crossbar with rope coils and an X lashing, black swallowtail banner, faction-painted sleeve, band and crossed blades, each edged in linen |
| `core:bandit_lean_to` | 464 -> 2080 | forked bark uprights and a 1.7 m ridge log, rafters past the ridge, patched camp-canvas tarp with a ragged front drape, olive and green brush clumps, a woven wattle east side, torn canvas on the west, bedroll, blanket, sack, mat |
| `core:bandit_tent` | 428 -> 986 | camp-canvas A-frame (two wedges plus overhanging slopes), wide red ridge band and gable trims, dark door with gathered curtains and rope ties, thick poles with rope coils, guy ropes, hem pegs with loops, leather patches, red bedroll |
| `core:bandit_tent_bell` | 516 -> 2094 | bell-curved lathe roof with seams and a patch, 0.88 m wall, red eave band with 18 scallops, tall pole top with a swallowtail pennant, wide dark door with gathered curtains, four guy ropes, a crate |
| `core:weapon_rack` | 591 -> 1647 | chunky oak A-frames on skids with iron bolts, top bar, slotted foot bar; three spears with red wraps and leaf tips, two broad swords with brass guards, a 0.42 m round shield (rim, rivets, boss, red stripe) |
| `core:guard_post` | 2088 -> 2240 | stout walnut tower (about 3.8 m, was 4.5) on stone footings, X-braced, plank deck with rails, stepped terracotta shingle roof with a finial, a big brass bell, a front ladder, a pennant |
| `core:market_stall` | 1400 -> 2477 | plank deck, walnut posts, cream canopy with a scalloped valance, back shelves of jars, pottery, bottles and cloth, walnut counter with oak planks, fruit crate, basket, cloth roll, brass crystal gadget, ledger, rope coil and sack |
| `core:mine_entrance` | 1702 -> 2472 | rounded rubble mound with moss, heavy timber portal (posts, header, lintel, braces), dark tunnel, rails on sleepers, the iron lantern on the east post |

**B10 vehicles and atlas settlements** (`docs/art/2026-11-19-model-pass/B10/`: `b10_vehicles.py` rewrites the 36
Vehicles pieces' materials only, so shapes, sockets, spin nodes and triangle counts are unchanged; `gen_b10_settle.py`
writes the three settlement looks; sheets, rounds and credits in `B10/notes.md`). Two new core materials:
`core:envelope_canvas` (image, cream sewn canvas panels, 180 px/m: the airship envelope) and `core:awning_ochre` (the
`cloth_stripe` recipe in ochre and cream: the steamboat canopy). Every settlement keeps `core:faction_paint` on its
banners and tower / mill roofs.

| kit | tris before -> after | the rebuild |
|---|---|---|
| `core:trader_airship` | 3990 -> 3990 | the 11-06 layout kept (the concept repeats it); sewn envelope canvas, wooden props, painted brass, painted-oak deck and crates |
| `core:river_steamboat` | 3166 -> 3166 | painted brass wheels, boiler and trim, brown oak deck, dark iron lower hull under the cream band, slate pilothouse roof, ochre-striped canopy, wooden crates |
| `core:merchant_crawler` | 3200 -> 3200 | painted-oak crates and slat sides, rope tarp straps, painted brass hubs and pod |
| `core:settlement_hamlet` | 1144 -> 1657 | six half-timbered cottages, dirt plaza with a roofed well and three paths, stone windmill with gallery, faction cap and linen sails, green and golden fields, hay, banner, trees |
| `core:settlement_town` | 2112 -> 3392 | 15 two-storey houses packed round a dirt plaza (gables alternately to the plaza) and an outer row, a tall clock tower with brass faces and a faction cone, market stalls, brass steam stacks, a field, trees |
| `core:settlement_keep` | 1208 -> 2290 | crenellated keep with a slate pyramid, flag and faction banners, two round towers with faction cones and curtain walls, cobbled yard and walled road, eight cottages, trees |

**B8 bridges** (generator `docs/art/2026-11-19-model-pass/B8/gen_b8.py`: it rewrites `core:plank_bridge`, transforms
`core:stone_span`, `core:wood_bridge` and `core:stone_bridge` from their pre-pass copies, and sets the instances'
params; sheets, concepts and notes in that folder; `bridge_sheet.sh` assembles a whole bridge (a per-cell line, side by
side lanes or a modular run) from the built pieces so it goes through `bin/kit-compare.sh` against its concept). New
core kit materials: `core:sandstone_ashlar` (painted honey-orange coursed ashlar, 256 px/m) and `core:mossy_ashlar`
(pale rosy-grey weathered blocks with moss in the joints, 256 px/m). Every connection table, side variant, `modular`
block and the part ids the gates read (`plank_N`, `pile_n` / `pile_s`, `deck`) are unchanged.

| kit | tris before -> after (middle / end / isolated, or start / middle / end) | the rebuild |
|---|---|---|
| `core:plank_bridge` -> `core:wood_bridge_shallow` / `_mid` / `_deep` | 684 / 792 / 900 -> 444 / 636 / 828 | honey `core:workshop_oak` planks on square dark `core:oak_beam` edge beams, chunky top rail, trestle bents of four square piles with an X on each outer face (lighter oak), capped and collared end posts (also the dock and water platform) |
| `core:stone_span` -> `core:stone_bridge_span` | 204 / 1356 / 608 -> 232 / 1468 / 980 | ashlar spandrels and parapets, 0.3 m cream voussoir ring, bold string course, two-block coping, painted flagstone deck, tall panelled newels with brass caps and finials |
| `core:stone_span` -> `core:ancient_bridge_span` | 204 / 1272 / 440 -> 232 / 1212 / 468 | mossy ashlar walls, pale flagstone deck, larger plain block newels with slab caps |
| `core:wood_bridge` (editor run) | 684 / 576 / 684 -> 1008 / 632 / 1008 | six wide boards on barked logs at the deck edges, chunky rope-wrapped posts, thick rope rails, big capped end posts, sawn log ends |
| `core:stone_bridge` (editor run) | 1802 / 1034 / 1802 -> 1264 / 1162 / 1264 | ashlar walls and ramps, flagstone deck and ramp slabs, thicker voussoirs, brass-capped parapet posts, landing pillars with big brass-and-crystal lanterns |

**Ice (the frozen cavern, 2026-11-19)** (generator `docs/art/2026-11-19-ice/gen_ice.py`, concept and sheets in that
folder): `frontier:ice_spires` (1x1, 858 tris): six chunky faceted ice spires leaning out of a ring of slate boulders,
frosted white tips, snow in the hollows; the frozen cavern's dressing (`frozen_ice_spires`). New core kit materials (2):
`core:glacier_ice` (teal-to-white ice ramp, roughness 0.15, emission 0.1) and `core:frost_snow` (blue-white snow).

**B9 cavern, overgrown and the vault column** (generators `docs/art/2026-11-19-model-pass/B9/gen_b9.py` (vault column,
stalagmite, crystal outcrop; its `Kit` adds `rod`, `rivets_y`, `blob` boulders and `tiered` drip spires to B5's),
`gen_b9_overgrown.py` and `gen_b9_mushrooms.py`; sheets, rounds and credits in `B9/notes.md`). Two new core image
materials: `core:flowstone` (ochre cave limestone with vertical drips over grey stone, 480 px/m) and `core:ivy_leaves`
(dense painted ivy, 600 px/m: vine curtains, ledge spill, mossy mounds). Light anchors and glow parts unchanged: the
glow mushrooms' caps stay `core:crystal` (light at 0.4 m under the big cap), the crystal outcrop's points stay
`core:crystal`/`core:crystal_calm` (its art asset swaps them for the glowing frontier materials) and keep the
`frontier:crystal_point` piece, the vault column's gauge glass stays `core:lantern_glass`. The edible glowcap cluster is
not in this pass (owner 2026-11-19: edible mushrooms become 2D plant sprites).

| kit | tris before -> after | the rebuild |
|---|---|---|
| `frontier:vault_column` | 338 -> 1638 | 2.1 m: tall riveted base with a thick brass trim slab, rusty riveted shaft (`core:iron_rust_painted`) with three brass bands, a bolted brass gauge with a glowing face and red needle at 60 % height, copper pipe up the east side with elbows, flanges and clamps, brass capital slab under an iron cap |
| `frontier:cavern_stalagmite` | 316 -> 1480 | six fat drip-tiered `core:flowstone` spires (1.6 m main) on a mound ringed with flowstone and pale stone lumps, moss patches, teal crystal shards |
| `frontier:crystal_outcrop` | 330 -> 778 | seven thick near-upright crystal points in a fan from five rounded beige boulders (`core:kerb_stone`), pebbles, moss sprigs |
| `frontier:cavern_glow_mushrooms` | 696 -> 1022 | six mushrooms with flared cream stems, wide glowing domes with a bell rim, cream spots and dim gills, on a leafy ivy mound with warm stones |
| `frontier:overgrown_roots` | 316 -> 1456 | a buttressed `core:painted_bark` knot at the back, five thick roots snaking forward and crossing, rootlets, moss pads, ferns, heaved sandstone paving and broken blocks |
| `frontier:overgrown_vines` | 1558 -> 1278 | a two-course sandstone ledge at 2.2 m with patchy ivy cushions and flowers, ivy spilling over its edge, a dense ivy mass and nine tapering strands with silhouette leaves |

## Biolab furniture (the biolab room, 2026-11-15)

Frontier's indoor lab pieces (biolab plan, spec 2026-11-15 §11.5), category `Biolab`, each drawn by the frontier def of
the same id and tagged `biolab` (any one in a closed, roofed room makes it a Biolab, [rooms.md](rooms.md)). Corner
origin, front +z, core's furniture materials only: `core:dark_oak` / `core:oak_plank` wood, `core:brass` trim,
`core:glass_pane` over teal fluid (`core:crystal_calm`; `core:crystal_soft` where it glows when powered, dimmed to
`core:crystal_dim` by the `off` variant that `visual_unpowered` draws).

| kit | footprint | triangles | look |
|---|---|---|---|
| `frontier:biochamber` (+ `_off`) | 1x2 | 688 | a brass-ribbed glass pod of teal fluid on an iron plinth (cell 0,0: the attunement bed), a copper dome, a rubber hose along the floor to a small banded copper boiler with a gauge at the side of the caregiver's cell (0,1) |
| `frontier:lab_bench` (+ `_off`) | 2x1 | 1112 | a dark-oak bench on iron legs with a lower shelf, a brass microscope, two flasks, a rack of four glowing tubes, papers, a back riser with three lidded jars and a small crystal lamp |
| `frontier:specimen_shelf` | 1x1 | 1192 | an open dark-oak shelf with brass shelf edges, eight lidded glass jars of teal fluid, a skull and a book |

**Agent recipe** (no window): `python3 gen_biolab_kits.py game/data/mods/frontier` (a scratch script writing the
JSON), then for each kit `./bin/editor-tool.sh kit.validate --file=game/data/mods/frontier/data/kits/<kit>.kit.json`
and `./bin/kit-build.sh game/data/mods/frontier/data/kits/<kit>.kit.json`; judged with
`./bin/kit-compare.sh frontier:<kit> game/data/mods/core/assets/kit/bookshelf.glb out.png` (the bench against
`research_desk.glb`) and in the world by `./bin/capture-biolab-room.sh` (windowed, muted:
`docs/art/2026-11-15-biolab-room/room.png`, the room beside the old outdoor biolab).

## Using a kit model

Point a structure's `visual` (a variant's or a connection mask's) at the built GLB with a `mod://` path:

```json
"5": { "visual": "mod://core/assets/kit/wood_wall_straight.glb", "rotation": 1 }
```

A connected structure can instead name a kit instance whose template carries a `connections` table
(`"connections": { "family": "wall", "ports": 15, "kit": "core:wood_wall" }`, see "Kit templates"): after content
resolves (and on every structure or kit reload) `KitTemplates.fill_structures` writes its `variants` from the kit's
outputs as `mod://<the kit's mod>/<output>`. A kit that cannot answer (unknown, no table, a missing output) logs
`[Content] WARN structures '<id>': connections.kit: …` and the def keeps its base visual.

`mod://<mod>/<path>` reads the file from inside that mod wherever the mod lives (the dev tree, an exported game, a
user mod folder), so a kit model needs no export filter. The mod must be enabled and the path mod-relative (no `..`,
`:` or `\`). A missing or unreadable file logs `[WorldStructures] …` and the structure keeps its cell fallback. Each
path is parsed once; every placed copy shares the result. Any GLB works here; only surfaces tagged with a kit material
(see below) are re-materialed.

## Particles

A kit can carry particle effects (`docs/modding/particles.md` defines the effects) on its sockets. They are metadata:
they never change a built GLB, so a particles-only edit needs no rebuild.

```json
"particles": [
  { "id": "core:lamp_motes", "socket": "head.base", "at": [0, 0.23, 0] },
  { "name": "moths", "id": "core:lamp_moths", "socket": "head.base", "at": [0, 0.43, 0], "when": "night" },
  { "id": "core:torch_smoke", "at": [0.5, 2.6, 0.5], "enabled": false } ]
```

| field | rule |
|---|---|
| `id` (required) | an effect id (`mod:name`) |
| `name` | unique in the kit; default = `id`. A second entry of the same effect needs its own `name` (`particles[2].name: duplicate name core:x`) |
| `socket` | `"<part id>.<socket id>"` (a piece part's socket, with that part's params, `at` and `rot` applied) or `"<socket id>"` (the kit's own `sockets`). Omitted = the kit origin |
| `at` | `[x, y, z]` metres. With a socket: an offset from it in KIT axes (the socket's `facing` does not turn it). Without: a kit-space point. Default `[0, 0, 0]` |
| `when` | as on a structure: one condition or a list, all must hold (`particles.md`) |
| `enabled` | `false` keeps the entry in the file, switched off. Omitted = on |

- **Kit space is the structure-local frame** a structure def's `particles[i].at` uses: the game turns the point with
  the structure's rotation exactly as it turns the model, and adds no cell centre. A kit that sits on a 1×1 cell is
  authored at x = z = 0.5.
- **Per output.** Every entry applies to every output. An output whose variant lacks the socket's part skips that
  entry; validation fails only when the socket exists in **no** output (`particles[1].socket: no socket head.top in
  any output`, or `no part ghost` when no output has the part).
- **Validation is positioned** (`particles[2].socket`, `particles[1].at`, `particles[1].when[1]`,
  `particles[1].x: unknown field`). In the editor and `bin/kit-build.sh` an unknown effect or condition is an error.
  At boot and on a live reload it only warns and the kit is kept:
  `[Content] WARN kits 'mymod:lamp': particles[1].id: unknown particle effect mymod:nope -- entry skipped, kit kept`.
  An entry naming an unknown **condition** is kept but never shown (the condition never holds) until a mod registers
  it: `… particles[1].when[1]: … -- entry off until the condition is registered, kit kept`. Anything else
  malformed drops the kit, like any kit error.
- **Resolve:** `KitParticles.resolve(kit, variant)` → `{ { name, id, at = {x, y, z}, when } }` in kit space for one
  output (disabled entries and missing sockets omitted). `KitParticles.name_of(entry)` gives an entry's name.
- **In game:** a structure or building whose `visual` is one of the kit's outputs shows these effects, merged with
  the def's own `particles` (a def can replace a kit entry by name or switch it off: [particles.md](particles.md)
  "Effects from the kit model"). Core's torch and crystal lamp get their effects this way.

### Particles panel (Kitbash editor)

The Kitbash editor previews, lists, places, drags and tunes a kit's `particles`: see
[kitbash-particles.md](kitbash-particles.md) (the preview payload, the inspector groups, every event an agent sends).

## At runtime

The first kit model loaded packs every enabled mod's kit material (the published catalog,
`render.kit.materials`) into one texture array: one 512x512 RGBA8 layer per material, a PNG of another size is resized
with a warning, and a non-white `tint` is baked into the layer. `roughness` fills the roughness layer when there is no
roughness image. All kit models then draw with **one shared material**. A material's `emission` is a per-layer
glow (the layer's emission in `layer_data`; at most 2048 layers); each model scales it by its `kit_glow` instance uniform (default 1),
which `structure_light.cpp` sets from the structure's light row `emission` (`emission_boost`; 0 while a blueprint or
unpowered).

A built GLB tags each surface's material with `extras.kit_material` (the kit material id). On load, every tagged
surface of a mesh is merged into one surface whose UV2.x is that material's layer; UV keeps the box-mapped UVs. A
surface naming a kit material that is not in the catalog (a disabled mod, a typo) keeps its own material, which is
the flat mean colour the build wrote (a GLB built before 2026-11-19: its embedded texture), and warns once per id:
`[KitSurface] <path>: unknown kit material <id>`.
Untagged surfaces are left alone. The material set is fixed for the session: a mod enabled later is picked up on the
next start. A tool that boots a different mod set in the same process calls `KitSurface.reset()`
(a native class, `src/graphics/structures/kit_surface.cpp`) first, so the next kit model packs the new catalog; it
also drops every cached model template (`VisualLoader.forget_materials()`).

**Reskinning without a rebuild.** A mod that declares a kit material with an existing id (say `core:oak_plank`, as a
recipe or an `image`) changes every kit model that uses it the next time the game starts; no GLB is rebuilt. Only the
pixels are swapped: `texel_density` is baked into a model's UVs when it is built, so overriding it changes nothing
until the kit is rebuilt.

A kit model loaded before the catalog is published (before core's `on_ready`) shows its preview material (the flat
mean colours) and is not kept as the template, so the next load of that path gets the shared material.

### Under construction

While a structure is built, its finished part rises from the ground in its **own** material and the blueprint ghost
draws the rest (`modules/senchara/src/graphics/structures/construction_materials.cpp`). One rule covers every model, so a new kind is
never drawn white (owner 2026-10-22: kit walls rose white, because the rising part copied colour from a
`StandardMaterial3D` only):

- **Clip:** every surface's shader includes `res://rendering/structures/shaders/construction_clip.gdshaderinc`. The mesh
  keeps its material and is cut per instance (`build_progress`, `build_height_min/max` instance uniforms). The kit
  surface shader does this. **A mod's custom structure shader adds the include** (`CONSTRUCTION_CLIP_VERTEX` at the top
  of `vertex()`, `CONSTRUCTION_CLIP_FRAGMENT` at the top of `fragment()`).
- **Solid:** a `BaseMaterial3D` (a Tripo or Blender model): a construction shader carries its colour, texture and
  normal map.
- **Fallback:** anything else is shown whole while it is built, with a warning `[Construction] <path>: its material
  cannot rise`.

Gate: `bin/check-kitbash.sh` "every structure visual rises in its own material" (every structure def's `visual` and
every connection variant's; a kit model must clip).

### Building materials (the slot material)

A structure built from a non-default stuff ([structures.md](structures.md) "Building materials (stuff)") is the
**same model**: its render row's `kit_swap` (`[slot_material, stuff kit_material]`) becomes the kit mesh's
`kit_swap` instance uniform (`res://rendering/structures/shaders/kit_swap.gdshaderinc`, in both kit shaders:
`(from0, to0, from1, to1)` layers; `-1` = none). The fragment draws the `to` layer wherever the vertex's layer is
`from`. One draw, one material, no new GLB. A model that is never remapped never has the uniform set.

⚠ **The swap is by layer, so the slot material must be used ONLY by the faces that change.** A wall whose panels and
posts were both `core:oak_plank` would turn its posts to stone too. Give the stuff-able part a material of its own
(the wall blueprint's `panel` and `door_leaf` are `core:oak_plank`, its `frame` is `core:oak_beam`; the bed's
`panel` is `core:pale_wood`, its frame `core:dark_iron`) and name it as the def's `stuff.slot_material`. If a kit
shares one, give it a dedicated material and rebuild the kit (`./bin/kit-build.sh`, "Building" above).

Gate: `bin/check-kit-swap.sh` (a stone wall's mesh carries grey stone's layer for the plank layer; a wooden wall's
carries none). It cannot see pixels: a headless run has no renderer.

**Stuff materials (2026-11-15, trade P2 Task 1).** Each stuff's look is one kit material: `core:gold` (gold ingot
blocks: `core:planks` 3 x 2 bricks, a wide `core:edge_wear` bevel, a bright yellow ramp times a broad sheen noise),
`core:jade` (deep green blocks with a faint `core:cells` mottle and light veins screened in), `core:copper_plate`
(square copper plates, bevelled, a little verdigris screened in) and `core:brass_plate` (olive brass in four
horizontal bands; frontier's alloy). `core:copper` and `core:brass` stay the props' small-part metals. The wall
kit's posts are `core:oak_beam`, so a gold wall keeps wooden posts (a stuff swaps one layer). Cost: every
material is one layer in BOTH shared arrays (albedo and roughness, 512 x 512 RGBA8 with mips): **2.67 MiB of
texture memory per material**, computed by `bin/check-kit-swap.sh` (`memory N layers` line; the dummy renderer
keeps no VRAM counter): core boot 56 -> 60 layers, 149.3 -> 160.0 MiB.

### Faction paint (2026-11-15, trade P2 Task 7)

A kit part drawn in **`core:faction_paint`** (a pale near-white cloth) wears its OWNER's colour on a colony or site
map: `FactionPaint.kit_swap(e)` (`faction_paint.lua`, called by the render snapshot) appends the pair
`[core:faction_paint, <faction paint_material>]` after the building-material pair, so it is the uniform's SECOND pair
and a stuffed, painted structure carries both. The owner is the structure's `core:faction`; the colour is the faction
def's `paint_material` (a kit material id, [factions.md](factions.md)); filter **`faction_paint_material (material,
faction, entity)`** may change it (return nil for unpainted). A faction with no paint, or a kit with no
`core:faction_paint` part, adds no pair (no batch split). The far atlas tints the same material by `atlas.colour`
(`atlas_settlements.lua` `M.TINT`).

`bandit_banner`'s sleeve, top band and sigil are `core:faction_paint` on black cloth (model pass B7; before it the
whole cloth was the slot; the band and sigil carry a fixed `core:linen` edge so every paint, black included, reads on the
black cloth): frontier's bandits paint it `core:wool_red` (the concept's crimson on black), elf raiders `core:wool_olive`, the orc warband and duskbeasts `core:wool_black`; the
trader factions (T8, their villages are site maps now) `core:crystal_calm` (river company, teal), `core:leather`
(caravaners, brown) and `core:gold` (sky consortium) -- existing kit materials, no new layer. To
paint your own model, give its colour parts `core:faction_paint` and rebuild it. Gate: `bin/check-kit-swap.sh` (the
bandit banner row) and `faction_paint.test.lua`.

## Limits

| limit | value | when exceeded |
|---|---|---|
| triangles per kit output | `KitBash.TRIANGLE_BUDGET` = 4000 | a kit error at `outputs.<name>` naming the count |
| generator and piece nesting | `KitBash.MAX_DEPTH` = 4 | `generators and pieces nest deeper than 4` at the part |
| composite node nesting | 8 | `composite nodes nest deeper than 8` |
| kit material layer | 512x512 RGBA8 (`KitMaterials.LAYER_SIZE`) | another size is resized at load, with a warning |
| texture graph render size | 16..1024 px square | an error from `KitTextureGraph.render` |

## Param schemas

Every primitive, generator and material node declares its parameters as a schema, a table `{ name = field }`.
`KitSchema.check(schema, params, path, errors)` returns the params with defaults filled in and appends
`{ path, message }` to `errors` for each problem (it never throws on bad params; a malformed schema is a programming error); `KitSchema.describe(schema)` returns the schema as
plain data. A param with no `default` is required.

| field key | meaning |
|---|---|
| `type` | `number`, `int`, `bool`, `string`, `color` (`#rrggbb`), `enum`, `vec2`, `vec3`, `list` |
| `min`, `max` | inclusive bounds for `number`, `int`, and each component of `vec2`/`vec3` |
| `default` | value used when the param is absent; its presence makes the param optional |
| `values` | the allowed strings for an `enum` |
| `of` | the item field for a `list` |
| `min_items`, `max_items` | length bounds for a `list` |
| `doc` | one line of help text |

Errors are positioned: `p.size` for a param, `p.stops[2]` for a list item, `p.colour` for an unknown param. Messages
include `required`, `unknown parameter`, `must be <= 0.5`, `expected 3 numbers`, `expected a whole number`.

`KitMath` (global, same boot step) holds the vector, YXZ Euler rotation (`compose`, `xform`) and `hash3` helpers the
geometry code uses; rotations are degrees in Godot's default order, so a kit's `rot` means what the inspector means.
