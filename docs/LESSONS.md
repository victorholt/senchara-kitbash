# Lessons ledger

What this library has paid for, newest last. Each entry: what happened, what we do now.

## Inherited from senchara/Duskwind (docs/modding/kitbash.md there)

- No bevels where pieces meet: a per-cell part that meets its neighbour flush must not bevel, or every cell edge
  draws a dark line.
- A written GLB embeds no images. Textures live once, as the material's PNG; the game draws from a shared layer array.
- Floor materials repeat once per cell (`texel_density` 512 at the 512 px layer).
- Limits: 4000 triangles per output, generators/pieces nest at most 4 deep.

## Extraction (2026-11-27)

### The builder's host calls, and what replaces each (`core/lua_host.hpp`)

Inventory by grep over the 16 copied Lua files (no `require`: senchara's boot `dofile`s each file and sets a global).

| senchara global | used by | here |
|---|---|---|
| `dofile` order in `boot/load_art.lua` | all | `lua/kit_host.lua` repeats it (KitMath, KitSchema, KitMesh, KitMaterials, KitBash, KitPieces, KitTemplates; then the `piece` part kind, material nodes, primitives, generators) |
| `Std.sorted_keys` (`lib/std.lua`) | kitbash, materials, pieces, templates, particles | copied into the host prelude |
| `log(msg)` | validate_set drops | C function; lines collect in `LuaHost::log()` |
| `ContentJson.decode` (`lib/json.lua`) | kitbash.cli_mesh, materials.cli_graph, templates | nlohmann/json pushed as Lua tables; same rules: null object value deletes the key, null in an array refuses the file, integral numbers are Lua integers (the builder tests `math.type == 'integer'`) |
| `Content.kits / kit_pieces / kit_materials` (`all`, `get`, `_resolved_set`) | materials.get, pieces.get, templates.get, kitbash.categories | a Lua table per kind filled from `Catalog` (later data dirs override by id); every def tagged `_source_mod` = its data dir's name |
| Content.resolve's `validate_set` per kind | -- | `KitHost.resolve`: materials, then pieces, drop invalid ones with a log line. Kits are not pre-dropped: `KitHost.build` validates the one asked for, so its own errors reach the caller |
| `blackboard.set` | KitMaterials.publish | not provided: publish is a game-runtime catalog push, never called |
| `hooks.on/off`, `STRUCTURE_TYPES` | KitTemplates.install / fill_structures | not provided: structure wiring is the game's |
| `mods.list`, `modfiles.list/read` | KitTemplates.instance_files (via cli_mesh) | not provided: the library builds per kit id, never through cli_mesh; a template builds nothing, each instance builds on its own |
| `Particles`, `ParticleValidate`, `KitEdit` | kit_particles.lua | not loaded: a kit's `particles` field is accepted and ignored (2 core kits carry one) |
| `JsonCanonical`, `EditorDocument`, `Basis` | kit_edit*.lua | not loaded (editor) |
| `json`, `kit_reload` deps | kit_reload.lua | not loaded (live reload) |

- Copied but unhosted: `kit_edit.lua`, `kit_edit_instance.lua`, `kit_edit_particles.lua`, `kit_particles.lua`,
  `kit_reload.lua`. They are kept so the next host (Godot, the editor) has them; nothing here runs them.
- The geometry pass runs once: `KitBash.validate` meshes every output, then a build meshes them again. `KitHost.build`
  validates with `{ mesh = false }` and does the triangle-budget check on its own single mesh pass (a template, which
  has no outputs, keeps the full validate so every variant is still meshed).
- Lua emits a triangle soup; `core/mesh.cpp` welds identical (position, normal, uv) vertices into an indexed surface
  (senchara: Godot's `SurfaceTool::index()`).
- The basic wall is `core:wood_wall` (an instance of the template `core:wall`, which has no outputs). Its `straight`
  piece spans x 0..1, z 0.35..0.65, y -0.013..3.58: the footing's `wobble` pokes 1.3 cm below the ground, so a y
  check needs 2 cm, not 1.

### GLB writer, catalog, CLI (Task 3)

- `core/glb_writer.cpp` writes glTF directly (senchara went through Godot's `GLTFDocument`). Same shape: nodes
  `kit_root` > `kit` + one node per named part at its pivot (vertices moved by -pivot), one primitive per kit material,
  `extras.kit_material` on each material (and, new here, on each primitive), no images/textures/samplers.
- Winding: the Lua builder emits counter-clockwise triangles. senchara reversed them for Godot (clockwise front faces)
  and Godot's glTF exporter reversed them back, so the file was CCW. Writing glTF directly, keep the Lua order.
- One glTF material per kit material per file; Godot wrote one per mesh surface, so a material used by the main mesh
  and a node appeared twice. Only the material list differs.
- `baseColorFactor` is the kit material's `tint` (sRGB -> linear), not senchara's mean albedo colour: there is no PNG
  decoder here, and the PNGs are not copied (`data/core` holds no `assets/`). A plain glTF viewer shows white-ish
  models until that lands.
- First full run over `data/core`: `built 97, failed 0, 366 GLBs written` (~7 s). Every one of the 366 matches the GLB
  senchara has committed for it on triangle count, kit-material set and node names. No kit needed senchara-only
  content, so none was removed (the brief expected some). Senchara-flavoured kits remain (settlement_*, trader_airship,
  merchant_crawler, river_steamboat, ley_reactor, glow_*, arcade_cabinet, realm_beacon...): pruning them by theme is
  an owner call, not a build failure.
- The two kits with `particles` (KitParticles not loaded) build; their particles are ignored.

### Review of chunk 1

- The builder's Lua is embedded: `cmake/embed_lua.cmake` turns `lua/*.lua` into byte arrays
  (`build/generated/kitbash_lua.cpp`; not raw string literals, MSVC caps one near 16 KB and `kitbash.lua` is 23 KB).
  `kit_host.lua` loads its files through the host's `kit_load(name)` instead of `dofile`. `LuaHost::open(lua_dir)` /
  `Builder::open(dirs, lua_dir)` / `build_kit(dirs, id, lua_dir)` with a `lua_dir` read every file from disk instead:
  the development path, so a modder iterates without rebuilding. The library holds no build-machine path.
- Two Lua builds in one process: `lua_static` and `kitbash_core` compile with hidden visibility (`C/CXX_VISIBILITY_PRESET
  hidden`, `VISIBILITY_INLINES_HIDDEN`), chosen over prefixing every Lua symbol because both games load the library
  inside a shared object (a GDExtension, a plugin): there our Lua never reaches the dynamic symbol table, so the game's
  Lua and ours cannot interpose. Limit: it does nothing for a *static* link of our `lua_static` and the game's Lua into
  the same executable or .so -- that is a duplicate-symbol link error (or one archive silently winning). A game that
  links that way needs the prefix rename (a `#define lua_x kb_lua_x` header force-included into lua_static and core).
  It also hides kitbash's own API, which is right for the static library; a shared kitbash build would need an export
  macro.
- No exception crosses the public API: `write_glb` catches `doc.dump()`'s throw on a non-UTF-8 name; `Catalog::load`
  uses `error_code` overloads, `u8string()` for paths, and a catch-all that returns `Result::fail`.
- The builder's result is read with raw access (`lua_rawget`/`lua_rawlen`), not `luaL_len`/`lua_getfield` under a
  pcall: raw reads run no metamethod so they cannot raise (only out-of-memory can), and a wrong type reads as empty. A
  pcall'd C reader would longjmp over C++ destructors (Lua is compiled as C).
- `write_glb` skips a surface with no triangles (glTF forbids a count-0 accessor); a surface whose normals/uvs do not
  match its positions fails the build with the kit, output and material named.

## The Godot runtime (2026-11-27, docs/runtime.md)

- Godot exits 0 even when an extension fails to load: `bin/build.sh godot --test` reads the check's own
  `kit_runtime_check: RESULT: OK (N passed, 0 failed)` line, and fails without it (proved with `GODOT=/usr/bin/true`).
- A fresh project loads no extension until `.godot/extension_list.cfg` exists: build.sh runs `--import` first.
  Godot rewrites `project.godot` when it runs; build.sh copies the committed one back.
- The headless (dummy) renderer compiles no shader: a broken shader passes headless. `--render` runs the check
  windowed too, where it asserts each shader lists its uniforms (proved: a typo in kit_surface fails it).
- `RenderingServer.global_shader_parameter_get_list()` is editor-only (an error at run time, and it returns nothing):
  `kitbash_night` is added once per process unless `ProjectSettings` has `shader_globals/kitbash_night`.
- Roughness is a per-layer float uniform, not senchara's second texture array of flat fills: half the memory. A
  material's `roughness_image` is not read yet (TODO, with recipe rendering).
- `data/core` has no PNGs and only one material has a `tint`, so core models draw white until recipe rendering lands;
  its `image` materials (the `*_painted` set and others) print a missing-file line each at load.
- TODO: senchara's lamp `pulse`, the real-light cap; the pool shader is not asserted by the check (only built).

## The kit app (2026-11-27, docs/app.md)

- One GDExtension (app + runtime sources + `loom_godot`), not two: the app calls the runtime as C++. LoomUI forces
  C++20 on the target, which broke two C++17-isms: `path::u8string()` is `std::u8string` (copy it through iterators)
  and `concept` is a keyword.
- Godot has already chdir'd into the project (`--path`) when the node runs: relative CLI paths resolve against `$PWD`.
- A plan may name a template kit (`core:hamlet_crossroads` places `core:palisade`), which builds nothing and
  `KitBuilder.build` returns `{}` with no error: the app shows the template's first instance.
- LoomUI detaches a host control (the night slider) and never frees it: the app frees it on exit, or Godot reports
  leaked RIDs as an `ERROR` line.

## Town layouts (2026-11-27, docs/plans.md)

- A generator that must give the same town on every platform cannot call libm's `sin`/`cos`/`atan2` (their last bit
  differs between libms) and cannot let the compiler fuse `a * b + c`: proved here, an arm64 build with
  `-ffp-contract=fast` grows a different seed-42 town, while x86_64 (Rosetta) and arm64 builds with
  `-ffp-contract=off` give the same bytes. `core/town_layout.cpp` has its own trig and the flag (CMakeLists); the test
  pins the town's hash. Not yet run on Linux or Windows.
- A town that grows in place needs each street piece's level tied to what it grows from: splitting streets by the ring
  each segment sits in left level-2 stubs floating off level-3 radials, and plots fronting streets that opened later
  than they did. Street levels are computed once (`Gen::levels`), never decrease along a street, and a plot opens no
  earlier than the street segment it fronts; the test checks the frontage against open streets.
- Where water presses two ring walls onto the same line, the outer one is dropped there (the inner one serves) --
  otherwise two walls ran side by side along a coast.
- Large baselines (an 18 x 14 inn) often find no room within their own ring between ring streets: they fall back to a
  later ring, then to a road outside the walls, and `GrownTown::missing` says when even that fails.
- Tapestry's game compiles only `core/catalog.cpp` and `core/plans.cpp` (game/CMakeLists.txt there): the layout
  parser lives in plans.cpp so `load_plans` links without `town_layout.cpp` (proved by linking a `load_plans` caller
  against those two files alone). Growing a town needs `town_layout.cpp` added there, with `-ffp-contract=off`.

## Baked shading, normal maps, the layer cap (2026-11-27, docs/format.md "Baked shading", docs/runtime.md)

- The "128-material cap" was not a hard cap: the shaders' per-layer values were `uniform float[128]` arrays, so past
  128 a layer still drew its albedo but read layer 127's emission / roughness / opacity (a `clamp`), not none as the
  docs said. Now one RGBAF texel per layer in a data texture (`texelFetch`), cap 2048 (the GPU's array-layer limit),
  `load` fails past it. Proved: the check draws layer 150 of 200 (red, emissive) in a SubViewport and reads the pixel;
  with the shader's layer clamped to 127 the pixel came back green and unlit and the check failed.
- AO rays: a vertex usually lies ON other faces (a floor corner at a wall's foot), so a ray-plane hit at t = 0 is
  every direction's or none's. The rule that works: within 1e-4 of the origin, a face blocks only where the ray enters
  its front; beyond, either face blocks. Front-faces-only made a vertex inside an overlapping part (a buttress against
  a wall) read fully open; any face at t >= 0 made the floor corner read 0. The fixture tests pin both.
- Per-vertex AO on a kit's big quads spreads one corner's darkness over the whole face (a plaster panel greys toward
  its eave). That reads as weathering at the tavern's scale; finer AO would need the builder to tessellate.
- Seams: a tiling piece bakes against copies of itself at +-its period, and its joint-plane faces stay open. Fading AO
  to 1 near the footprint edge (the other option) would have drawn LIGHT stripes at every joint instead of dark ones.
- `COLOR_0` survives Godot's glTF import as written (the check writes ao 0.25 / sky 0.75 and reads them back from the
  merged mesh): no sRGB conversion. `convert`'s merge must carry `ARRAY_COLOR`, or the bake is silently dropped.
- The godot check pinned "11 human:* materials"; Tapestry's kit now has 24, so the check was red before this round.
  It now asserts >= 11 and that every one loads its PNG.

## The kit app, threaded (2026-11-27, docs/app.md "Threading")

- The "grey window" was not the open kit: startup was ~2 s, then the dock queued EVERY kit without a cached thumbnail
  and built one per two frames on the main thread -- ~47 s (190 kits over Tapestry's dir) of a window at a few frames a
  second. Now only the tiles on screen are built, on workers. The next biggest main-thread cost was not Lua but
  `KitLibrary.load`'s PNG decode, resize, normal derivation and mipmaps (~450 ms): split into `prepare` (Images only,
  any thread) and `finish` (textures, shaders, the night global: main thread).
- A worker reads its data dirs when it picks a job up, not when the job was queued, and paths are per generation:
  with one shared GLB path an older build finishing late overwrote the edit the view was about to load.
- An MCP call that waits must hold the calls behind it, or a pipelined `kb_select` / `kb_shot` races the `kb_open`
  before it. The stress check passed at first with the wait removed: its last kit had already been built by an
  earlier check (`kit_build` of the anvil). A check of "waits for the build" needs a kit nothing built yet.
- LoomUI's `press_rects()` reports a node scrolled out of its ScrollContainer at its scrolled position, so "on screen"
  = the rect meets the dock's area; a dock tile names its own key (`tile:kit|<id>`) so it can be found there.
- The brief said "Tapestry's 173 kits": its kit dir holds 93 kit files; the app lists 190 with data/core's.
