# senchara-kitbash

One engine-free C++17 kitbash library shared by two games, **Duskwind** and **Tapestry**.

A kit is JSON data: primitives, generators and reusable pieces with params and sockets, kit templates and their
instances, and named `outputs`. The builder (Lua 5.4, embedded) turns a kit into per-material triangle surfaces, and
the library writes each output as a GLB with no embedded images.

Extracted from senchara/Duskwind by the same author: the Lua builder and the core kit data are copied from that game;
the glue it took from the game's runtime is replaced by a small host API (`core/lua_host.hpp`, see `docs/LESSONS.md`).

## Layout

- `core/` -- the library (`kitbash_core`): Lua host, catalog, mesh build, GLB writer, style packs, plans.
- `lua/` -- the builder (from senchara, unchanged where possible).
- `data/core/` -- kits, pieces, kit materials, style packs (`styles/`, see `docs/style-packs.md`) and town/room
  plans and town layouts (`plans/`, see `docs/plans.md`; a layout is grown into a town by `core/town_layout.hpp`).
- `cli/` -- the `kitbash` command line tool.
- `godot/` -- the Godot runtime, a GDExtension (`docs/runtime.md`; `./bin/build.sh godot --test`).
- `app/` -- the kit app: preview kits and plans, edit and save kits (the Duskwind kitbash editor's layout), an MCP
  server for agents (`./bin/app.sh --mcp`), render sheets against concept art (`docs/app.md`;
  `./bin/build.sh app --test`, `./bin/app.sh --mcp-check`). Uses LoomUI (`third_party/loomui`, a submodule).
- `tests/` -- one executable per `tests/<area>_tests.cpp`; `tests/data/` holds fixture data dirs.
- `docs/format.md` -- the kit format; `docs/LESSONS.md` -- the ledger.

## Build

```sh
./bin/build.sh          # configure + build into build/
./bin/build.sh --test   # ... then run every test; each must print RESULT: OK with at least one case judged
```

**Run the kit app:** `./bin/app.sh` (add `--tapestry` to load Tapestry's human kits). See [docs/app.md](docs/app.md).
