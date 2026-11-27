#!/usr/bin/env bash
# Build (incrementally) and open the kit app.
#   ./bin/app.sh                       the library's own data/core
#   ./bin/app.sh --data=/path/to/kit   add a game's kit data dir (repeatable), e.g. Tapestry's mods/core/kit
#   ./bin/app.sh --tapestry            shortcut: add ../tapestry/mods/core/kit beside this checkout
# Any other flags go to the app (see docs/app.md: --kit=, --style=, --plan=, --night=, --shot=, --sheet=...).
# GODOT=/path/to/Godot overrides the engine (default: ~/Applications/Godot.app).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
G="${GODOT:-$HOME/Applications/Godot.app/Contents/MacOS/Godot}"
ABUILD="$ROOT/build-app"
P="$ROOT/app"

cmake -S "$ROOT" -B "$ABUILD" -DCMAKE_BUILD_TYPE=Release -DKITBASH_APP=ON >/dev/null
cmake --build "$ABUILD" --target kitbash_app -j "$(sysctl -n hw.ncpu 2>/dev/null || nproc)" >"$ABUILD/app-build.log" 2>&1 \
    || { tail -30 "$ABUILD/app-build.log"; echo "build failed (log: build-app/app-build.log)"; exit 1; }

cp "$P/project.godot" "$ABUILD/project.godot.keep"   # Godot rewrites it when it runs: put it back afterwards
trap 'cp "$ABUILD/project.godot.keep" "$P/project.godot"' EXIT
# a fresh project loads no extension until it has been imported once
[ -f "$P/.godot/extension_list.cfg" ] || "$G" --headless --path "$P" --import >"$ABUILD/import.log" 2>&1 || true

args=(--data="$ROOT/data/core" --cache="$ABUILD/kit_cache")
for a in "$@"; do
    case "$a" in
        --tapestry) args+=(--data="$(cd "$ROOT/.." && pwd)/tapestry/mods/core/kit") ;;
        --data=*)   args+=(--data="$(cd "${a#--data=}" && pwd)") ;;   # the app needs absolute paths
        *)          args+=("$a") ;;
    esac
done
"$G" --path "$P" -- "${args[@]}"
