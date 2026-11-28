# The kit app (`app/`)

**Quick start:** `./bin/app.sh` builds (incrementally) and opens the app on `data/core`; `./bin/app.sh --tapestry`
also loads Tapestry's kit dir (`../tapestry/mods/core/kit`); `--data=<dir>` adds any data dir (relative paths are
fine here); every other flag passes through (`--kit=`, `--style=`, `--plan=`, `--night=`, `--shot=`, …).
`./bin/app.sh --mcp` serves the app to an agent over MCP ("MCP" below).

A standalone Godot project for looking at, editing and saving kits, and looking at plans. Its layout and its MCP tools
are ported from senchara's Duskwind kitbash editor (senchara `docs/modding/kitbash-editor.md`,
`docs/modding/editor-agents.md`). No GDScript: `app/main.tscn` holds
one C++ node, `KitApp` (`app/src/`), in ONE GDExtension (`kitbash_app`) that also carries the runtime classes
(`godot/src/kit_library.cpp`, `kit_builder.cpp`) and LoomUI's Godot adapter (`loom_godot`, from the submodule
`third_party/loomui`, branch `main`).

Why one extension, not the app plus `kitbash_godot`: KitApp calls `KitLibrary` / `KitBuilder` and reads plans
(`core/plans.hpp`) as plain C++; across two extensions each would carry its own godot-cpp and the app could only reach
the runtime through `Object::call`. LoomUI's surface must be registered by its host anyway (Tapestry's game does the
same: game + `loom_godot` in one dylib).

## Build and run

```sh
git submodule update --init third_party/loomui   # build.sh does this when it is missing
./bin/build.sh app            # build-app/ -> app/bin/libkitbash_app.<platform>.template_debug.<arch>.dylib
./bin/build.sh app --test     # + four windowed shots (a wall, a plan, a town, the whole window), the drag check, the MCP smoke
GODOT=~/Applications/Godot.app/Contents/MacOS/Godot
$GODOT --headless --path app --import   # once, on a fresh checkout: a project loads no extension before it
$GODOT --path app -- --data=data/core --data=../tapestry/mods/core/kit
```

Godot rewrites `app/project.godot` when it runs; build.sh restores the committed copy (restore it by hand after a
manual run if git shows it changed). Godot exits 0 even when the extension fails to load: trust the `kit_app:` lines.

## The window

The Duskwind editor's **KITBASH workspace**, in LoomUI (`app/src/kit_app_ui.cpp`, `app/ui/app.css`): senchara's
editor shell (`game/data/mods/editor/ui/components`: EdShell, EdTop, EdRail, EdToolbar, EdViewport, EdDock, EdOutline,
EdInspector, EdStatus), its colours (`docs/claude-design/.../duskwind-editor.css` tokens as the owner's screenshot shows
them) and its icons (`app/ui/icons`, copied from `game/data/mods/editor/icons`). One document tree over the whole
window; the viewport is a `pointer-events: none` hole the 3D view shows through. The reference is
`docs/ref/duskwind_kitbash_editor.png`; `docs/ref/port_compare.png` sets it beside this app at the same kit and size
(`--resolution 1906x1068 ... --kit=core:bandit_banner --panel --shot=...`, over a copy of `data/core` whose
`assets/kit_materials` is senchara's baked PNGs: `data/core` ships the material recipes only, so here every material
falls back to its tint and kits render pale).

![](ref/port_compare.png)

| Duskwind (senchara) | here | |
|---|---|---|
| **header** (EdTop): brand + `EDITOR` badge, crumb (mod / version), document tabs (file name, dirty dot, ×, ‹ › slide), search, Hot-reload `F5`, Play in game | brand `KITBASH` + `EDITOR`, crumb `Data / <data dir> <library version>`, one tab per kit or plan shown this session (× closes; an unsaved document keeps its edits), ‹ › when they overflow, search (typing filters the KITS tree, Enter opens the first kit or plan that matches), Hot-reload (`F5`: re-read every data dir) | ported; **Play in game dropped**: the app has no game to hand a kit to |
| **rail** (EdRail): one button per editor | the same seven icons; only Kitbash is live, the others are dimmed and say so | adapted |
| **toolbar** (`editors/kitbash.lua` tools): `KITBASH`; Select `V` / Move `G` / Rotate `R`; grid `0.05 0.1 0.25 0.5`; Mirror X `M`, Duplicate, Delete; Turntable `T`; Undo / Redo / Save | the same buttons, icons and keys | ported |
| **viewport** (KitViewport, KitStage, KitCamera): the dark stage (32 m floor, a line every 0.5 m, warm key light with shadows, cool fill), 40 degree camera at yaw 35 / pitch 35, framed on the kit's bounding sphere; chips `Kit`, `Part`, `Grid`; click picks; a press on a part with Move / Rotate (or on the selection with any tool) drags it -- Move on the horizontal plane through the point grabbed, by grid steps; Rotate about Y, 0.5 degree per px snapped to 15 -- one undo step per drag | the same (the window's camera is widened so the hole spans 40 degrees and shifted to centre on the hole); orbit is a drag elsewhere (left or right), wheel zooms | ported; left out: socket markers and click-to-snap (`snap_to_socket` through `kb_edit`), panning |
| **asset dock** (KitAssetDock, kit_dock.lua, KitThumbnails): Kits / Pieces / Materials / Primitives / Generators / Effects, search, tiles grouped by category; a kit opens, a piece / primitive / generator ARMS (the next view click places it, grid-snapped; Esc or a right click drops it), a material paints the selection | the same tabs, search and grouping (kits by `category`, `Other` last; pieces by category; materials and primitives / generators by mod). Kit tiles show a 3D thumbnail (`app/src/kit_app_thumbs.cpp`: an offscreen 192 px SubViewport, KitStage's lights, a fixed yaw 35 / elevation 35 camera fitted to the box, cached as `<cache>/thumbs/<kit>.png`, re-rendered when the kit file is newer; only the tiles on screen are built, on the workers (Threading below); `bin/app.sh` puts the cache under `build-app/`); a material shows its baked albedo when the data dir has it | ported; pieces / primitives / generators show an icon, not a render; Effects is empty (the library ignores particles); no drag-a-material-onto-a-part |
| **KITS tree** (EdOutline, kit_providers.lua): filter; a folder per mod with its kit count; kits with their part count; the open kit expanded to its parts with `kind · material` | the same, then folders for town plans, town layouts and room plans (collapsed) | ported; the tree does not scroll itself to the open kit |
| **INSPECTOR** (EdInspector): `Properties`; header (icon, id, `KIT`, mod/path); groups Kit (id, mod, file, parts, triangles, Save into), a selected part's group, Outputs, Materials (used), Particles | the same groups and order; the Part group (`at`, `rot`, `material`, one row per schema param: a bool a toggle, an enum a segmented choice, a vec one field per component, a list read-only) or an instance's Template group; plus Style (the style pack) | ported; Save into is fixed to the owning file's mod (the app writes only the file a kit came from) |
| **status bar** (EdStatus) `<N> kits · <kit>` ... `Editors · N` | `<N> kits · <kit or plan>`, the last message (a refusal shows its positioned error); grid, `unsaved`, `MCP`, the night slider, `Editors · 1` | ported |
| splitters (side width, dock height, outline height), modular run preview, particle panel | -- | left out: fixed sizes (header 46, rail 54, toolbar 42, dock 330, side 516, status 22 px; `KitApp::LEFT_W` / `RIGHT_W` / `TOP_H` / `BOTTOM_H`), the run needs the game's previewer, the library ignores particles |

Keys (Duskwind's, on the selection; each press is one undo step; while a text field has focus it gets the keys):
`V` / `G` / `R` = Select / Move / Rotate, arrows = move one grid step along -X / +X / -Z / +Z, PageUp / PageDown = +Y /
-Y, `Q` / `E` = rotate +90 / -90 about Y (`Shift` 15), `M` = mirror across X, `Ctrl/Cmd+D` = duplicate, `Delete` /
`Backspace` = remove, `Ctrl/Cmd+Z` = undo, `Ctrl/Cmd+Shift+Z` / `Ctrl+Y` = redo, `Ctrl/Cmd+S` = save, `Esc` = drop an
armed tile, else deselect, `F` = frame the selection (else the kit), `1` / `3` / `7` = front / side / top, `T` =
turntable (14 deg/s), `F5` = Hot-reload.

- **Preview**: Duskwind's stage (above; under a plan the floor stretches to cover it). A kit is built on a worker
  (Threading below) into the cache dir and shown through `KitLibrary.instantiate`; its `base` output, else `straight`,
  else the first. Until it is built the viewport shows a `Loading` chip (an edit keeps the old model up meanwhile). A **template** (a kit that builds nothing, e.g. `core:palisade`) shows its first instance
  (`core:palisade_stakes`). The camera aims at the middle of the hole the panels leave.
- **A plan**: its bounds (white), walls / pieces as their kits at `x, z, rotation`, streets as flat ribbons, plots as
  outlines tinted by size (small green, medium yellow, large orange) with a label `id / size w x d / baseline` and a
  1 m tick out of the front, anchors as small balls by kind (seat blue, stand white, counter orange, bed violet) with
  a facing tick and an `id (kind)` label.
- **A town layout** (docs/plans.md): grown with `--seed` (default 1) on `--site` (none = an open plain) and shown to
  `--level` (default 3: what has opened by that town level): water (blue), the square, streets as ribbons, bridges
  (grey), the walls as their kits, plots as filled outlines turned to their street (tinted by size, harbour plots
  violet) with a 1.5 m tick out of the front, baselines labelled. The status bar counts plots, streets and bridges; a
  baseline with no room prints `kit_app: layout <id>: no room for baseline <id>`. Layouts are listed under **Town
  layouts** in the outline, and `kb_open {"plan": <layout id>}` shows one.

### Town layout shots

Tapestry's town wall, tower and gate kits (`data/examples/tapestry_town`), seen from the front (`--yaw=0
--pitch=-55 --dist=300`):

```sh
T=../tapestry/mods/core/kit
RIVER='{"roads":[180,90,290],"river":{"points":[[165,0],[176,66],[163,132],[181,220]],"width":12}}'
$GODOT --path app -- --data=data/core --data=$T --data=data/examples/tapestry_town --layout=tapestry:town_human \
  --seed=5 --site="$RIVER" --level=1 --yaw=0 --pitch=-55 --dist=300 --shot=out/town_river_l1.png
```

| level 1 | level 2 | level 3 |
|---|---|---|
| ![](shots/town_river_l1.png) | ![](shots/town_river_l2.png) | ![](shots/town_river_l3.png) |

The same town on a river, growing: a lopsided walled core, straight wall runs between corner towers, the square and
the keep at its back, the arriving roads wandering in through the gates, the east road bridging the river; at level 2
houses spill out along wall fragments and lanes round the core's wall; at level 3 the outer wall takes in a deep
district on one side and a thin strip behind the keep, pressed flat against the river and the plan's edge, and houses
line the roads past its gates and over the bridge.

| a coast (seed 3: roads 180, 290, 10; sea to the east) | an open plain (seed 2, the layout's gates) |
|---|---|
| ![](shots/town_coast.png) | ![](shots/town_plain.png) |

On the coast both walls keep off the shore, a quay street runs along it and harbour plots (violet) line its water side.
Against the target (`tapestry/docs/art/style/target_city_grown.jpg`): the walls, the off-centre core and the
wandering streets read like it; the plots are sparser (block interiors stay empty: no gardens or yards are generated),
the lanes are more numerous and stubbier than its few branching streets, and the front wall often runs along the
plan's edge. Honest limits of the look: plots are flat tiles (the game puts the buildings), streets are uniform ribbons with no
paving at junctions, the 1 m grid stays at the origin, and on a coast a road that comes in beside the keep can run
close along the wall.

## Threading

The main thread never builds a kit (owner: "use async/threading and not try to load every model at once").

- **Startup**: `_ready` reads only the catalog, the plans and the edit host (~50 ms over Tapestry's kits), lays out
  the panels and queues the open kit; the material images decode on a thread (`KitLibrary::prepare`, ~450 ms) and
  are uploaded on the main thread when they are in (`KitLibrary::finish`: textures and shaders stay main-thread).
  The log says `kit_app: first frame <ms>` and `kit_app: kit ready <id> <ms>` (both since Godot started). Over data/core
  + Tapestry's kit dir with an empty cache: first frame ~0.6-0.8 s, the open kit ~0.85-1.0 s (before: 2.1 s for both,
  then ~47 s of a juddering window while every kit's thumbnail was built on the main thread).
- **Workers** (`app/src/kit_jobs.cpp`): hardware threads - 1 (at least one) `std::thread`s, each owning its own
  `kitbash::Builder` (one Lua state per thread; never shared), over one priority queue under a mutex + condvar.
  Priority -1 = an MCP `kit_build`, 0 = what the view shows (a kit, or a plan's kits), 1 = thumbnails of the dock tiles
  on screen. Showing something else drops the queued priority-0 jobs; a dock look every 6 frames replaces the queued
  priority-1 ones (it may have scrolled). Nothing builds the rest. A worker writes each GLB as a temp file and renames
  it into `<cache>/glb/<generation>/<output path>`, then posts the result to an inbox. Nothing in a worker touches a
  Godot object. std::thread over Godot's WorkerThreadPool because each worker keeps a Builder (catalog + Lua, ~50 ms to
  open) for its whole life, and the queue needs priorities and cancelling.
- **Generations**: the workers' data dirs (the data dirs + the unsaved documents' overlay, Editing below) change on
  every edit, undo, save and re-read; each change is a new generation. A worker re-opens its Builder when it next
  picks up a job; a result built for an older generation is dropped. Paths are per generation, so a late build never
  overwrites the file the view loads. `<cache>/glb` and `<cache>/edit` are wiped at start.
- **Main thread** (`pump_builds`, each frame): takes the inbox, loads finished GLBs into the library's cache for about
  4 ms (at least one per frame), then shows the view again once nothing it waits for is left; renders at most one
  thumbnail per two frames.
- **MCP**: `kb_open`, `kb_edit`, `kb_undo` / `kb_redo`, `kb_save`, `kb_rebuild`, `kb_frame` answer once the view is
  built (`kb_open` with `wait: false` answers at once, `pending: true`); `kit_build` answers when its job lands;
  `kb_shot` waits for the view; a call waits at most 120 s, then is refused. While a call waits, later calls stay
  queued, so a client never races its own earlier call. `kb_state` says `shown` (the kit whose model is on screen) and
  `pending`. `--shot` / `--sheet` / `--check-drag` count their frames only once the view is built.
- **Shutdown**: `_exit_tree` stops the queue, lets running builds finish and joins every worker and the image thread.

## Editing

Every edit is one of the library's own **KitEdit ops** (`lua/kit_edit.lua`, `kit_edit_instance.lua`: the ops
senchara's editor and its `kit.edit` command run), hosted by `KitEditHost` (`app/src/kit_edit_host.cpp`, a second Lua
state over the same catalog; core is untouched): `add_part`, `move`, `set_transform`, `rotate`, `mirror`,
`duplicate`, `remove`, `set_material`, `set_param`, `set_instance_param`, `snap_to_socket`. A batch is ONE undo step;
it is refused whole (nothing changes, the status bar shows `ops[i] <op>: <path>: <message>`) when an op refuses or
the result fails `KitBash.validate`. An inspector field commits on Enter or blur; its text parses as JSON (else it is
a string), empty = back to the default, and a whole number typed over a float stays a float (`2.0`).

- **Documents** (`KitDoc`): a kit's file is read on first show and kept for the session, so switching kits keeps its
  edits; Rebuild keeps unsaved documents and re-reads the rest.
- **Live preview**: an unsaved document is written to an overlay data dir (`<cache>/edit/<generation>/<n>/<its data
  dir's name>/kits/<its file>`) added after the data dirs; the next worker to build re-opens over them (one catalog
  load per edit, off the main thread) and the kit rebuilds, so the viewport shows the edit while the file on disk is
  untouched.
- **Save** (`Save`, `Ctrl/Cmd+S`, `kb_save`): refused while the document fails `KitBash.validate` (nothing written).
  Otherwise the kit's **canonical JSON** -- keys sorted, 2-space indent, one value per line, a final newline,
  integers and floats kept apart (`nlohmann::json::dump(2)`; all 97 `data/core` kits are byte-identical to it) --
  over its own file, then a full re-read. Only the saved kit is re-serialised: every other file stays as it is. A
  hand-formatted file (Tapestry's kits are 1-space, unsorted) is rewritten canonical on its first save; the inspector
  says so beforehand. Saving an unchanged canonical document writes the same bytes.
- Not ported: Duskwind's Save also builds the kit's GLBs into its mod and rebuilds a template's instances; here the
  build lands in the cache (`kit_build` writes one on demand), and a saved template's instances rebuild when shown.

## MCP

`./bin/app.sh --mcp [--data=... --kit=...]` runs the app (windowed: a shot needs a renderer) as an MCP server over
**stdio**, senchara's transport (`EditorMcpServer`, `bin/editor-mcp.sh` there): newline-delimited JSON-RPC 2.0 on
stdin, read on a thread (`app/src/kit_mcp.cpp`) and answered from `_process`; each reply is one stdout line prefixed
`MCP| `, and `bin/app.sh` passes only those lines through (unprefixed) while the rest of Godot's output goes to a log
whose path it prints on stderr. Closing stdin quits the app. No network port. Both protocol eras, as senchara's:
`initialize` (2025-11-25, 2025-06-18, 2025-03-26, 2024-11-05) and `server/discover` / a `_meta` protocol version
(2026-07-28; another gets -32022); `ping`, `tools/list`, `tools/call`; no batches. Relative paths are taken against the
directory the app was started from. Every answer is `{ok, errors: [{path, message}], ...}` (`isError` = not ok).

Register it with Claude Code:

```sh
claude mcp add kitbash-app -- /abs/path/to/senchara-kitbash/bin/app.sh --mcp --data=/abs/path/to/mods/core/kit
```

| tool | params | does |
|---|---|---|
| `kit_validate` | `file` | senchara's: a kit file checked by `KitBash.validate`, every problem positioned |
| `kit_describe` | `file?` | senchara's: the palette -- primitives / generators with param schemas, pieces, materials, `edit_ops`; with a file, the kit too |
| `kit_edit` | `file`, `ops`, `out?` | senchara's: KitEdit ops by name (`{"op": "move", "id": "seat", "delta": [0, 0.1, 0]}`), written canonical to `out` or the file, only when ok; `added` = a new part's id |
| `kit_build` | `file`, `style?` | senchara's, adapted: a kit file of a loaded data dir built into the cache (`built` = `{variant: GLB path}`), not into its mod |
| `kb_list` | -- | `kits`, `styles`, `town_plans`, `town_layouts`, `room_plans` |
| `kb_open` | `kit?`, `plan?`, `style?` | show (and open for editing) a kit, or a plan or town layout; switch the style pack first |
| `kb_select` | `part` | select a part (`""` = the kit) |
| `kb_edit` | `ops` | the ops on the open kit, one undo step; the viewport shows the result; `dirty`, `selected`, `added` |
| `kb_undo` / `kb_redo` | -- | |
| `kb_save` | -- | Save (above): `file`, `changed`, `reformatted` |
| `kb_rebuild` | -- | Rebuild |
| `kb_view` | `yaw?`, `pitch?`, `distance?`, `preset?` | Duskwind's `kb_view`: degrees, yaw 0 = in front on +Z, pitch above the horizon; `front` / `side` / `top` |
| `kb_frame` | -- | Duskwind's `kb_frame` |
| `kb_shot` | `out`, `panel?` | a PNG of the window (panels hidden unless `panel`), answered after the frame is drawn: `path`, `width`, `height` |
| `kb_state` | `doc?` | kit or plan, style, file, selection, `dirty`, part ids, triangles; `doc` adds the document |

The `kb_*` names are the Duskwind editor's events (`kb_select`, `kb_view`, `kb_frame`, `kb_save`, `kb_undo`, ...):
senchara drives its live editor through those Lua events, and its MCP server only runs file commands. Senchara
commands left out (game-specific): `map.*`, `character.*`, `rig.*`, `painted.*`, `creature.*`, `humanoid.*`,
`audio.*`, `perk_*`, `element.*`, mod packing, and the particle ops (`add_particle`, `move_particle`, `set_particle`,
`remove_particle`: the library does not host `Particles`).

## Arguments (after `--`)

| | |
|---|---|
| `--data=<dir>` | a data dir, repeatable, later overrides by id; relative to the shell's directory. Default: `data/core` |
| `--kit=<id>`, `--plan=<id>`, `--style=<id>` | what to show first (default `core:wood_wall`) |
| `--layout=<id> [--seed=N] [--site=<json or file>] [--level=1..3]` | grow and show a town layout (`--plan=` takes a layout id too); `--site` is inline JSON (starting `{`) or a file |
| `--yaw=<deg> --pitch=<deg> --dist=<m>` | the camera (default 35, -35, fitted to the model) |
| `--night=<0..1>` | the night |
| `--cache=<dir>` | where built GLBs (`glb/<generation>/`), edit overlays and thumbnails go (default `user://kit_cache`) |
| `--shot=<png>` | render one frame (after 12 frames, so textures upload and shaders compile), print `kit_app: shot <png> <w>x<h>`, quit 0. The panels are hidden unless `--panel` |
| `--mcp` | serve MCP on stdin / stdout (use `bin/app.sh --mcp`, which filters stdout) |
| `--check-drag` | the drag check (below): print `kit_app: drag check OK` or `kit_app: ERROR ...`, quit 0 / 1 |
| `--sheet=<png> --kit=<id> --concept=<image>` | a side-by-side PNG: the concept image (scaled to the window height) on the left, the model at a three-quarter view (yaw 45, pitch -35 unless given) cropped square on the right |

A shot whose data, kit or plan kit fails prints `kit_app: ERROR ...` and quits 1 without a PNG. Shots need a window
(the kit shaders compile only under a real renderer): never `--headless`.

## The render-sheet loop

Compare a kit with its concept art, change the kit JSON, compare again:

```sh
T=../tapestry
$GODOT --path app -- --data=data/core --data=$T/mods/core/kit \
  --sheet=out/tavern_sheet.png --kit=core:bandit_lean_to --concept=$T/docs/art/concepts/human/tavern.jpg
```

(Any kit works; there is no human building kit yet.) Open the PNG, read the silhouette, proportions and materials
against the concept, edit, run again. For an interactive loop, run the app and press Rebuild after each save.

## The check (`bin/build.sh app --test`)

Four windowed shots into `build-app/shots/`: `core:wood_wall`, `core:hamlet_crossroads` in `core:plain_timber`,
`core:town_grown` grown on a river site (seed 3), and **`panel`**: the whole window (`--panel`, 1906 x 1068,
`core:bandit_banner`), taken after the dock's thumbnails are rendered. Each fails unless its log has the
`kit_app: shot <png>` line, the PNG exists, 64 sampled pixels hold at least 4 colours (not one flat fill), and the log
has no `ERROR` / `kit_app: ERROR` / `KitBuilder:` line. Proved failing with `GODOT=/usr/bin/true` (no shot line) and
with a plan whose kit built nothing (an ERROR line).

Then the **startup check** (skipped without a Tapestry checkout beside this one; `TAPESTRY_KIT=` overrides): the
window over data/core + Tapestry's kit dir with an empty cache, `core:bandit_banner`, `--panel --shot`; it fails
unless `kit_app: first frame` is under 3000 ms, the kit becomes ready, the shot is written and the log has no ERROR or
leak line. It prints `kit_app startup: OK (first frame N ms, kit ready N ms, N thumbnails built of N Tapestry kits)`.

Then the **drag check** (`--check-drag` on `core:bandit_banner`): a Move drag and a Rotate drag sent as mouse events
through the viewport's own input handler; each must change the part by whole grid steps (Y untouched) / by -30 degrees
for 60 px, add exactly ONE undo step, and two undos must restore the document. Proved failing with a drag that
committed every frame (`Move left 10 undo steps, not 1`). Then the MCP smoke (below).

## The MCP smoke (`bin/app.sh --mcp-check`)

`app/tests/mcp_smoke.py`, a real stdio client: it starts `bin/app.sh --mcp` over a scratch data dir holding copies of
`core:bench` and `core:anvil` (so `data/core` is never written), then `initialize`, `tools/list` (all 16 tools),
`kb_list`, `kb_open`, `kb_select`, `kb_edit` (a move: dirty), a refused `kb_edit` (`no part nope`, `isError`),
`kb_shot` (a PNG, kept as `build-app/shots/mcp.png`), `kb_undo` (clean), `kb_save` of the clean document (the file is
byte-identical), `kb_edit` + `kb_save` (the part moved 0.1 m, the anvil copy untouched, canonical text),
`kit_validate`, an unknown parameter refused, `kit_describe`, `kit_edit` into `out` (the source untouched),
`set_instance_param` on `core:wood_wall` (in memory, never saved), `kb_state`, `kb_open` of a plan, `kit_build` of the
anvil copy (GLBs written), and the **stress**: 20 `kb_open` sent at once (19 with `wait: false`, the last
`core:forge` waiting), which must all be answered, the last only once `core:forge` is on screen, and 2 s later
`kb_state` must still show `core:forge` (a superseded build landing late must not take the view; proved failing with
`kb_open` taken out of the calls that wait); then it closes
stdin and needs exit 0 and a log with no `ERROR`, `kit_app: ERROR` or `leaked` line. It prints
`RESULT: OK (N passed, 0 failed)`. `bin/build.sh app --test` runs it after the shots (`kit_app mcp: RESULT: ...`).
