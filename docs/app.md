# The kit app (`app/`)

**Quick start:** `./bin/app.sh` builds (incrementally) and opens the app on `data/core`; `./bin/app.sh --tapestry`
also loads Tapestry's kit dir (`../tapestry/mods/core/kit`); `--data=<dir>` adds any data dir (relative paths are
fine here); every other flag passes through (`--kit=`, `--style=`, `--plan=`, `--night=`, `--shot=`, …).

A standalone Godot project for looking at kits and plans while you edit their JSON. No GDScript: `app/main.tscn` holds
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
./bin/build.sh app --test     # + two windowed shots (a wall, a plan), each judged (below)
GODOT=~/Applications/Godot.app/Contents/MacOS/Godot
$GODOT --headless --path app --import   # once, on a fresh checkout: a project loads no extension before it
$GODOT --path app -- --data=data/core --data=../tapestry/mods/core/kit
```

Godot rewrites `app/project.godot` when it runs; build.sh restores the committed copy (restore it by hand after a
manual run if git shows it changed). Godot exits 0 even when the extension fails to load: trust the `kit_app:` lines.

## The window

- **Left panel** (LoomUI, `app/ui/app.css`): the data dirs, **Rebuild** (re-reads every data dir, forgets the built
  kits and shows the current kit or plan again: edit JSON, press Rebuild), the style packs (`default` = the first pack
  for a kit with abstract parts), a **day/night** slider (`KitLibrary.set_night`, the sun and sky follow), a filterable
  list of kits, then the town plans and room plans.
- **Preview**: drag (left or right button) to orbit, wheel to zoom. A 1 m grid (every 10th line brighter), a sun
  with shadows, a procedural sky. A kit is built with `KitBuilder` into the cache dir and shown through
  `KitLibrary.instantiate`; its `straight` output, else `base`, else the first. A **template** (a kit that builds
  nothing, e.g. `core:palisade`) shows its first instance (`core:palisade_stakes`).
- **A plan**: its bounds (white), walls / pieces as their kits at `x, z, rotation`, streets as flat ribbons, plots as
  outlines tinted by size (small green, medium yellow, large orange) with a label `id / size w x d / baseline` and a
  1 m tick out of the front, anchors as small balls by kind (seat blue, stand white, counter orange, bed violet) with
  a facing tick and an `id (kind)` label.

## Arguments (after `--`)

| | |
|---|---|
| `--data=<dir>` | a data dir, repeatable, later overrides by id; relative to the shell's directory. Default: `data/core` |
| `--kit=<id>`, `--plan=<id>`, `--style=<id>` | what to show first (default `core:wood_wall`) |
| `--yaw=<deg> --pitch=<deg> --dist=<m>` | the camera (default 45, -30, fitted to the model) |
| `--night=<0..1>` | the night |
| `--cache=<dir>` | where built GLBs go (default `user://kit_cache`) |
| `--shot=<png>` | render one frame (after 12 frames, so textures upload and shaders compile), print `kit_app: shot <png> <w>x<h>`, quit 0. The panel is hidden unless `--panel` |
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

Two windowed shots, `core:wood_wall` and `core:hamlet_crossroads` in `core:plain_timber`, into `build-app/shots/`.
Each fails unless its log has the `kit_app: shot <png>` line, the PNG exists, 64 sampled pixels hold at least 4
colours (not one flat fill), and the log has no `ERROR` / `kit_app: ERROR` / `KitBuilder:` line. Proved failing with
`GODOT=/usr/bin/true` (no shot line) and with a plan whose kit built nothing (an ERROR line).
