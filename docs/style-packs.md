# Style packs

One recipe, many looks. A kit says *what* goes where (a wall here, a roof there); a **style pack** says what a wall
and a roof *are* in one culture's look. Build the kit with each pack and you get one model per style.

New in this library (senchara has none). Code: `core/styles.{hpp,cpp}`; the catalog loads `<data dir>/styles/`.

## An abstract part

A kit part may give `"part": "<name>"` instead of a `primitive`, `generator` or `piece` (giving both is an error).
The name is an open vocabulary -- `wall`, `roof`, `door`, `window`, `sign`, `trim`, `chimney`, `floor`, `beam`, or
anything a mod and its packs agree on. Abstract parts may sit in the kit's `parts` and in a variant's `add`; a variant
removes or `set`s one by its `id` as usual. (Not in pieces or templates: they are expanded by the Lua builder, after
the style is applied.)

```json
{ "format": "kit", "version": 1, "id": "styled:hut",
  "parts": [ { "id": "back", "part": "wall", "at": [1, 0, 0.1] },
             { "id": "front", "part": "wall", "at": [1, 0, 1.9], "params": { "size": [2, 2.4, 0.1] } },
             { "id": "roof", "part": "roof", "at": [1, 2.4, 1] },
             { "id": "door", "part": "door", "at": [1, 0, 1.98], "material": "core:red_paint" } ],
  "outputs": { "base": "assets/kit/styled/hut_{style}.glb" } }
```

(`tests/data/styled/kits/style_hut.kit.json` is this kit, with a concrete step and an `open` variant.)

## A style pack

One JSON per file in `<data dir>/styles/`; a later data dir overrides a pack by id, like every other kind.

```json
{ "format": "style", "version": 1, "id": "core:plain_stone",
  "parts": {
    "wall": { "primitive": "core:box", "params": { "size": [2, 2.4, 0.3], "bevel": 0.03 }, "material": "core:grey_stone" },
    "roof": { "primitive": "core:box", "params": { "size": [2.2, 0.2, 2.2] }, "material": "core:roof_slate" },
    "door": { "primitive": "core:box", "params": { "size": [0.8, 1.8, 0.05] }, "material": "core:dark_oak" } } }
```

Each entry under `parts` holds concrete kit-part fields (see `format.md` "Kit file"): one of `primitive`, `generator`
or `piece`, its `params`, a `material`, optionally `at` / `rot` / `node`. Extra top-level fields (`label`) are
ignored. `data/core/styles/` holds two neutral test packs, `core:plain_timber` and `core:plain_stone`.

## The merge rule

For each abstract part, the built part is:

1. the pack's entry for its name, copied;
2. then every top-level field of the kit's part except `part` **replaces** the pack's field of the same name -- `id`,
   `at`, `rot`, `node`, `material`, and any other;
3. except `params`, which merges **one key deep**: each key the kit gives replaces the pack's key of that name
   (a whole value: a kit `size: [2, 2.4, 0.1]` replaces the pack's whole `size` array), and each key only the pack
   gives stays;
4. `part` is dropped.

So in the example, `front` with `core:plain_stone` is
`{ "id": "front", "primitive": "core:box", "params": { "size": [2, 2.4, 0.1], "bevel": 0.03 }, "material":
"core:grey_stone", "at": [1, 0, 1.9] }`, and the door keeps `core:red_paint` in every style. The result is then
validated by the builder like any part, so a kit param the pack's primitive does not take is an error at that part.

## Building

- `{style}` in an `outputs` path is the style id's name after the colon (`core:plain_stone` -> `plain_stone`).
- A kit **needs a style** when it has an abstract part or a `{style}` output. `Builder::build(kit, style)` builds it
  with that pack; `MeshData::style` records which. A kit that needs none ignores the style (an unknown id is still an
  error).
- CLI: `kitbash build <dirs>... --out <dir> --style <id>` (repeatable) or `--all-styles` (every pack in the
  catalog): a kit that needs a style builds once per style, so K styles give K files per output entry; other kits
  build once. With more than one style, every output of a styled kit must contain `{style}` (or K builds would
  write one file) -- an error naming the output.

Named errors:

| case | error |
|---|---|
| unknown style id | `unknown style core:no_such_style` |
| a part the pack does not define | `kit styled:hut: part roof asks for part 'roof', which style partial:walls_only does not define` |
| an abstract part, no style given | `kit styled:hut: part back is an abstract part and needs a style; none was given` |
| a `{style}` path, no style given | `kit <id>: an output path uses {style} but no style was given` |
| a pack that is not `format: style`, `version: 1`, with an object `parts` | `style <id>: format must be "style", version 1` |

## Picking a style per race (in a game)

The library does not know races; a game maps them. Keep a table in the game's data, e.g.
`{ "human": "tapestry:timber_frame", "dwarf": "tapestry:carved_stone", "elf": "tapestry:living_wood" }`, and either
build every model ahead of time (`--all-styles`, then load `hut_<style name>.glb` for the settlement's race) or call
`Builder::build(kit, styles[race])` at load time. A town plan (`docs/plans.md`) lists the styles it suits, so the same
race key picks the plan and the pack.
