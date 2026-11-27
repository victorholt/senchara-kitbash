# Lessons ledger

What this library has paid for, newest last. Each entry: what happened, what we do now.

## Inherited from senchara/Duskwind (docs/modding/kitbash.md there)

- No bevels where pieces meet: a per-cell part that meets its neighbour flush must not bevel, or every cell edge
  draws a dark line.
- A written GLB embeds no images. Textures live once, as the material's PNG; the game draws from a shared layer array.
- Floor materials repeat once per cell (`texel_density` 512 at the 512 px layer).
- Limits: 4000 triangles per output, generators/pieces nest at most 4 deep.

## Extraction (2026-11-27)
