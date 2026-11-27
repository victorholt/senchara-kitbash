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
