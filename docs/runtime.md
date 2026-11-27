# The Godot runtime (`godot/`, target `kitbash_godot`)

A GDExtension (C++, godot-cpp pinned to `godot-4.5-stable`: the bindings floor, loads in any newer 4.x editor) that
draws kit GLBs in a game. Ported from senchara's engine module (`KitSurface`, `VisualLoader`, `StructureLight`); the
shaders are embedded as code, so a game ships no `.gdshader` files.

## Build and embed

```sh
./bin/build.sh godot                  # build-godot/ -> godot/tests/check/bin/libkitbash.<platform>.template_debug.<arch>.dylib
./bin/build.sh godot --test           # + the headless check (RESULT line required)
./bin/build.sh godot --test --render  # + a windowed run: the shaders compile only under a real renderer
```

A game copies the library into its project's `bin/` and a `.gdextension` like `godot/tests/check/kitbash.gdextension`:
`entry_symbol = "kitbash_library_init"`, `compatibility_minimum = "4.5"`. A game that is itself a GDExtension can
instead add `godot/src/*.cpp` to its own target (call the `GDREGISTER_CLASS` lines of `register_types.cpp` from its
initializer) and link `kitbash_core`; see `docs/LESSONS.md` on the two-Lua rule.

## Classes

**`KitLibrary`** (RefCounted; main thread)

| method | |
|---|---|
| `load(data_dirs: PackedStringArray) -> bool` | the catalog under the dirs (later override by id); every kit material becomes one 512x512 RGBA8 layer of ONE `Texture2DArray`, in id order. The layer is the material's `image` PNG (or a rendered recipe's `outputs.albedo`, when the file exists), resized to 512 if needed and multiplied by `tint`; with no PNG, a swatch of `tint` (white when none). A missing `image` file is a printerr, not a failure |
| `material_count()`, `material_ids()`, `layer_of(id)` (-1 = unknown) | |
| `material_info(id) -> {layer, image, tint, roughness, emission, opacity, soft}` | `image` is the PNG actually loaded ("" = a swatch) |
| `albedo_array()`, `shared_material()`, `glass_material()` | the one array; the one `ShaderMaterial` every kit model draws with; its glass twin |
| `instantiate(glb_path) -> Node3D` | a copy of the kit model (absolute path or `res://`; `GLTFDocument` at run time). Decoded and converted once per path; copies share the meshes. Null + printerr on a bad path or file |
| `clear_cache()` | forget the decoded models (also on `load`) |
| `set_swap(node, ["from", "to", ...])`, `swap_vector(pairs)` | per-instance layer remap, two pairs at most |
| `apply_light(node, light: Dictionary)` | a lamp (below); `{}` removes it |
| static `set_night(0..1)`, `get_night()` | the night |

**Conversion** (senchara's `KitSurface::_convert_mesh`): in each mesh, the surfaces whose material carries
`extras.kit_material` (the GLB writer's tag; Godot keeps it as the material's `extras` meta) merge into ONE surface on
the shared material, every vertex's UV2.x = its layer; faces of a material with `opacity` < 1 go into one more surface
on the glass material. An untagged surface, or one naming an unknown material (printerr once per id), keeps its own.
Named parts (`node` in the kit: a door leaf, an orb) are their own child `MeshInstance3D`s, converted alike.

**`KitBuilder`** (RefCounted): `open(data_dirs) -> bool`, `kit_ids()`, `style_ids()`, `needs_style(kit_id)`,
`build(kit_id, style_id, out_dir) -> {variant: path}` (each output written to `<out_dir>/<output path>`; empty on
failure), `last_error()`. One Lua state: main thread only.

**`KitLight`** (OmniLight3D): made by `apply_light`. **`KitRuntimeCheck`** (Node): the check project's node.

## The shader

`kit_surface`: `albedo_array` (sampler2DArray), `layer_emission[128]`, `layer_roughness[128]`; per instance `kit_glow`
(1), `kit_glow_day` (-1), `kit_swap` (vec4(-1)); global `kitbash_night`. ALBEDO = the layer at (UV, UV2.x after the
swap), ROUGHNESS = the layer's, EMISSION = ALBEDO x the layer's emission x the glow. `kit_surface_glass` adds
`layer_opacity[128]`, `layer_soft[128]` (premultiplied blend, no depth write, both faces; a `soft` layer is an additive
light shaft or mist). Past 128 materials a layer still draws, without emission, roughness or opacity (a warning).

## Swap

`set_swap(model, ["core:oak_boards", "core:dark_oak"])` sets the instance uniform `kit_swap` = (from layer, to
layer, -1, -1) on every kit mesh under `model`: one model, a different building material, no new mesh or material.

## Night and lamps

`KitLibrary.set_night(n)` sets the global shader parameter `kitbash_night` (added at run time unless the project
declares it under Shader Globals) and is read every frame by night-only `KitLight`s. `apply_light(model, light)`, all
fields optional:

| field | default | |
|---|---|---|
| `color` | white | `Color`, `"#rrggbb"` or `[r, g, b]` |
| `energy` | 0 | the OmniLight3D's energy; 0 = glow only, no light node |
| `range`, `height` | 4, 1 | the light sits at the models' centre, `height` up ... |
| `at` | none | ... or at this model-local `[x, y, z]` / `Vector3` |
| `flicker` | 0 | 0..1: the energy wobbles (three sines, phased by the model's spot) |
| `night_only` | false | energy x night; glow from `day_emission` (day) to `emission` (night) on the GPU |
| `emission`, `day_emission` | 1, = emission | the kit glow multiplier (`kit_glow`, `kit_glow_day`) |
| `glow`, `glow_radius` | 0, 1.6 | a ground pool: an additive disc (one shared material), x night when `night_only` |

Not ported: senchara's `pulse` (a slow breath of light, glow and pool), the real-light cap (`MAX_REAL`), per-surface
emission of non-kit (Tripo) materials, construction clip and see-through dither (game features).
