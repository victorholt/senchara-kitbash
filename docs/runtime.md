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
| C++ only: `prepare(data_dirs)` / `finish(prepared)` | `load` in two halves: `prepare` reads and decodes every image (Images only, safe on any thread), `finish` uploads them and makes the materials (main thread). The kit app runs `prepare` on a thread at start |
| `material_count()`, `material_ids()`, `layer_of(id)` (-1 = unknown) | |
| `material_info(id) -> {layer, image, tint, roughness, emission, opacity, soft, normal_image, normal_strength}` | `image` / `normal_image` are the PNGs actually loaded ("" = a swatch / a derived normal map) |
| `normal_array()` | one RG8 tangent-space normal layer per albedo layer, same order (below) |
| `layer_data()` | a `count` x 1 RGBAF texture, one texel per layer: (emission, roughness, opacity, soft) |
| `albedo_array()`, `shared_material()`, `glass_material()` | the one array; the one `ShaderMaterial` every kit model draws with; its glass twin |
| `instantiate(glb_path) -> Node3D` | a copy of the kit model (absolute path or `res://`; `GLTFDocument` at run time). Decoded and converted once per path; copies share the meshes. A `request`ed path is finished from its prepared arrays instead (waiting for its worker if it is still reading). Null + printerr on a bad path or file |
| `request(glb_path)`, `is_ready(glb_path) -> bool` | the async API: `request` reads and converts the model on a `WorkerThreadPool` task (a cached or pending path: nothing); `is_ready` = the next `instantiate` costs only the finish (about 0.1 ms) or a copy |
| C++ only: `prepare_model(path)` / `finish_model(prepared)` | the same in two halves for a host with its own threads: `prepare_model` (any thread, after `load`, never during it) returns a `std::shared_ptr<PreparedModel>`; `finish_model` (main thread) makes the meshes and nodes, caches the model, returns a copy |
| `clear_cache()` | forget the decoded models (also on `load`); waits for requests still reading |
| `set_swap(node, ["from", "to", ...])`, `swap_vector(pairs)` | per-instance layer remap, two pairs at most |
| `apply_light(node, light: Dictionary)` | a lamp (below); `{}` removes it |
| static `set_night(0..1)`, `get_night()` | the night |

**Conversion** (senchara's `KitSurface::_convert_mesh`): in each mesh, the surfaces whose material carries
`extras.kit_material` (the GLB writer's tag; Godot keeps it as the material's `extras` meta) merge into ONE surface on
the shared material, every vertex's UV2.x = its layer; faces of a material with `opacity` < 1 go into one more surface
on the glass material. An untagged surface, or one naming an unknown material (printerr once per id), keeps its own.
Named parts (`node` in the kit: a door leaf, an orb) are their own child `MeshInstance3D`s, converted alike.

**Loading models off the main thread.** `prepare_model` does not use `GLTFDocument`: it reads the GLB itself -- the
subset `core/glb_writer` writes (one binary buffer, float attributes, unsigned indices, triangles, nodes moved by
`translation` only, every primitive on a known kit material) -- and merges each mesh's surfaces into the solid and
glass arrays as the conversion above does, with GLTFDocument's winding swap (a, c, b) and its tree (a root `Node3D`
named after the file, the GLB's nodes under it). Only Packed arrays and Strings: safe on any thread. A file outside the
subset (rotation/scale/matrix, textures, skins, an untagged or unknown material, a name GLTFDocument would rewrite)
comes back `fallback` with the reason in `error`, and `finish_model` decodes it the `instantiate` way. The result
equals the sync path's in nodes, names, transforms, surfaces, materials, indices and layers; positions, normals and UVs
differ by the sync path's import quantisation (GLTFDocument compresses them: up to 0.33 mm, 2.6e-4 and 5.3e-4 on
Tapestry's kits), the bake colours not at all. The template cache and the pending requests sit behind a mutex.

The godot check proves it on 50 of Tapestry's built kits (`--glbs`, from `KITBASH_GLBS`, default
`../tapestry/game/project/assets/kit/human`; without it, the check's own kits under 50 names), through `request` and
through `prepare_model` on 8 plain threads, and prints the main thread's cost per model: windowed (Metal, M-series),
`instantiate` mean 4.3-4.7 ms (max 9.5) against 0.10 ms (max 0.9) to finish a requested one.

**`KitBuilder`** (RefCounted): `open(data_dirs) -> bool`, `kit_ids()`, `style_ids()`, `needs_style(kit_id)`,
`build(kit_id, style_id, out_dir) -> {variant: path}` (each output written to `<out_dir>/<output path>`; empty on
failure), `last_error()`. One Lua state: main thread only.

**`KitLight`** (OmniLight3D): made by `apply_light`. **`KitRuntimeCheck`** (Node): the check project's node.

## The shader

`kit_surface`: `albedo_array`, `normal_array` (sampler2DArrays), `layer_data` (sampler2D, read with `texelFetch`); per
instance `kit_glow` (1), `kit_glow_day` (-1), `kit_swap` (vec4(-1)); global `kitbash_night`. ALBEDO = the layer at
(UV, UV2.x after the swap), ROUGHNESS = the layer's, EMISSION = ALBEDO x the layer's emission x the glow + the sky
term. `kit_surface_glass` reads opacity and soft from the same `layer_data` (premultiplied blend, no depth write, both
faces; a `soft` layer is an additive light shaft or mist); it takes no AO or normal map.

**The material cap is 2048** (`KitLibrary.MAX_LAYERS`, the common GPU limit on texture array layers); `load` fails past
it with a printerr. It was 128: the per-layer values were `uniform float[128]` arrays (and past 128 a layer read layer
127's values, through a clamp). Memory, not the cap, is the real limit: a layer costs ~1.33 MB of albedo + ~0.67 MB of
normals with mipmaps (200 materials: ~400 MB of VRAM).

**Baked shading** (the GLB's `COLOR_0`, docs/format.md "Baked shading"): `COLOR.r` = ambient occlusion, `COLOR.a` = sky
visibility; a GLB without it converts with white (no AO, full sky). Tunables, set on `shared_material()`:

| uniform | default | |
|---|---|---|
| `kit_ao_strength` | 1 | `AO = mix(1, ao, strength)`: Godot multiplies it into the ambient light |
| `kit_ao_light_affect` | 0.5 | Godot's `AO_LIGHT_AFFECT`: how much the AO darkens direct (diffuse and specular) light too |
| `kit_sky_strength`, `kit_sky_color` | 0.12, (0.55, 0.62, 0.75) | a soft hemisphere light: EMISSION += ALBEDO x colour x sky x strength x AO, so roofs and open walls read at dusk; 0 = off |
| `kit_normal_depth` | 1 | scales every layer's normal map (Godot's `NORMAL_MAP_DEPTH`); 0 = flat |

**Normal maps.** Each layer's normal map is the material's `normal_image` (a tangent-space PNG, OpenGL convention: green
up, Godot's and Blender's) when it loads, else derived at `load` from the layer's final albedo: luminance as height, a
wrapping 3x3 Sobel, slope x 24 x `normal_strength` (default 1, modest; 0 = flat). Stored RG8 (the shader rebuilds z),
half the memory of RGBA. The tangent frame is not in the GLB: the shader derives it per pixel from screen derivatives
of the box-projected UVs (a cotangent frame, with `sign(det)` so it holds whichever way the screen's y runs). Chosen
over GLB tangents because kit UVs are planar per face, so the derived frame is exact on every flat face; old GLBs and
non-kit meshes get normal maps with no rebuild; and the merge in `convert` stays position/normal/uv/colour. Cost: a
few ALU per pixel, and on a smooth-shaded curved part the frame is per triangle (a faint facet in the bumps).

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
