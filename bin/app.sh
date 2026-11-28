#!/usr/bin/env bash
# Build (incrementally) and open the kit app.
#   ./bin/app.sh                       the library's own data/core
#   ./bin/app.sh --data=/path/to/kit   add a game's kit data dir (repeatable), e.g. Tapestry's mods/core/kit
#   ./bin/app.sh --tapestry            shortcut: add ../tapestry/mods/core/kit beside this checkout
#   ./bin/app.sh --mcp                 the app as an MCP server over stdio (docs/app.md "MCP"): stdout carries ONLY the
#                                      JSON-RPC replies; Godot's own output goes to a log whose path is printed on stderr
#   ./bin/app.sh --mcp-check           the MCP smoke: a real stdio client drives a copy of data/core (list, open, edit,
#                                      save, shot, a refused call, stdin closed) and prints a RESULT line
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
# A project loads no extension until it has been imported, and an import made before the library was rebuilt
# can leave Godot with NO extension: an empty grey window that never draws (it happened, for hours). So:
# the built library must exist, and the project is re-imported whenever the library is newer than the import.
LIB="$(ls "$P"/bin/libkitbash_app.* 2>/dev/null | head -1)"
[ -n "$LIB" ] || { echo "kit app: the app library was not built into app/bin (see build-app/app-build.log)" >&2; exit 1; }
if [ ! -f "$P/.godot/extension_list.cfg" ] || [ "$LIB" -nt "$P/.godot/extension_list.cfg" ]; then
    "$G" --headless --path "$P" --import >"$ABUILD/import.log" 2>&1 || true
    touch "$P/.godot/extension_list.cfg" 2>/dev/null || true
fi

if [[ "${1:-}" == "--mcp-check" ]]; then
    shift
    python3 -I "$ROOT/app/tests/mcp_smoke.py" "$ROOT" "$@"
    exit
fi

args=(--data="$ROOT/data/core" --cache="$ABUILD/kit_cache")
mcp=0
for a in "$@"; do
    case "$a" in
        --tapestry) args+=(--data="$(cd "$ROOT/.." && pwd)/tapestry/mods/core/kit") ;;
        --data=*)   args+=(--data="$(cd "${a#--data=}" && pwd)") ;;   # the app needs absolute paths
        --mcp)      args+=("$a"); mcp=1 ;;
        *)          args+=("$a") ;;
    esac
done
if [[ $mcp == 0 ]]; then
    # Watchdog: the app prints "kit_app: first frame" once it draws. Godot opens a window (grey, forever) even when
    # the extension failed to load, so no line within the deadline means it never started: say so and close it.
    RUNLOG="$ABUILD/app-run.log"
    : >"$RUNLOG"
    "$G" --path "$P" -- "${args[@]}" > >(tee -a "$RUNLOG") 2>&1 &
    pid=$!
    for _ in $(seq 1 ${KITAPP_START_TIMEOUT:-60}); do
        grep -q "kit_app: first frame" "$RUNLOG" && break
        kill -0 "$pid" 2>/dev/null || break
        sleep 1
    done
    if kill -0 "$pid" 2>/dev/null && ! grep -q "kit_app: first frame" "$RUNLOG"; then
        echo "kit app: NOT STARTED after ${KITAPP_START_TIMEOUT:-60}s -- the extension did not load (an empty grey window). Closing it." >&2
        grep -iE "error|extension|gdextension" "$RUNLOG" | head -20 >&2
        echo "full log: $RUNLOG" >&2
        kill "$pid" 2>/dev/null; sleep 1; kill -9 "$pid" 2>/dev/null
        exit 1
    fi
    wait "$pid"
    exit
fi
# MCP: the client's pipe is Godot's stdin (EOF ends the app); only `MCP| ` lines reach stdout, unprefixed.
LOG="$(mktemp "${TMPDIR:-/tmp}/kit_app_mcp.XXXXXX")"
echo "kit-app-mcp: log $LOG" >&2
set +e
"$G" --path "$P" -- "${args[@]}" 2>>"$LOG" \
    | awk -v logf="$LOG" '/^MCP\| /{ print substr($0, 6); fflush(); next } { print >> logf; fflush(logf) }'
code=${PIPESTATUS[0]}
[[ $code == 0 ]] || echo "kit-app-mcp: exited $code; log: $LOG" >&2
exit $code
