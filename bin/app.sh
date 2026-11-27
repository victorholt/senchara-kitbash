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
# a fresh project loads no extension until it has been imported once
[ -f "$P/.godot/extension_list.cfg" ] || "$G" --headless --path "$P" --import >"$ABUILD/import.log" 2>&1 || true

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
    "$G" --path "$P" -- "${args[@]}"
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
