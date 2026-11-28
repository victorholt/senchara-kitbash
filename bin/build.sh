#!/usr/bin/env bash
# build.sh [--test] -- configure + build into build/; --test then runs every tests/*_tests.cpp executable.
# build.sh app [--test] -- the kit app (app/, KITBASH_APP=ON) into build-app/, the .dylib into app/bin/; --test renders
# a wall, a plan, a grown town layout and the full window (--panel) and checks each PNG and log, runs the drag check
# and the MCP smoke (docs/app.md).
# build.sh godot [--test] [--render] -- the GDExtension (KITBASH_GODOT=ON) into build-godot/, the .dylib into
# godot/tests/check/bin/; --test runs the check project headless, --render also windowed (the shaders compile only
# under a real renderer). Env: GODOT (the editor binary), KITBASH_HUMAN_KIT (Tapestry's mods/core/kit, a data dir
# with real PNGs; default: the sibling checkout ../tapestry), KITBASH_GLBS (a dir of built kit GLBs for the async
# model check; default: ../tapestry/game/project/assets/kit/human, skipped when absent).
# A test passes only when it prints `RESULT: OK (N passed, 0 failed)` with N > 0: the count is read, not just the exit
# code, so a test that judged nothing fails.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

if [[ "${1:-}" == "app" ]]; then
    shift
    ABUILD="$ROOT/build-app"
    [[ -f "$ROOT/third_party/loomui/CMakeLists.txt" ]] || git -C "$ROOT" submodule update --init third_party/loomui
    cmake -S "$ROOT" -B "$ABUILD" -DCMAKE_BUILD_TYPE=Release -DKITBASH_APP=ON >/dev/null
    cmake --build "$ABUILD" --target kitbash_app -j "$JOBS"
    [[ "${1:-}" == "--test" ]] || exit 0
    G="${GODOT:-$HOME/Applications/Godot.app/Contents/MacOS/Godot}"
    [[ -x "$G" ]] || { echo "FAILED: no Godot at $G (set GODOT)"; exit 1; }
    P="$ROOT/app"
    OUT="$ABUILD/shots"
    rm -rf "$OUT"; mkdir -p "$OUT"
    cp "$P/project.godot" "$ABUILD/project.godot.keep"   # Godot rewrites it when it runs
    "$G" --headless --path "$P" --import >"$ABUILD/import.log" 2>&1 || true   # writes .godot/extension_list.cfg
    bad=0
    # Windowed: the kit shaders compile only under a real renderer. Godot exits 0 even when the extension fails to
    # load, so a shot passes only on the app's own `kit_app: shot` line, a PNG that is not one flat colour, and no
    # ERROR line in the log.
    shot() {
        local name="$1"; shift
        local png="$OUT/$name.png" log="$OUT/$name.log"
        # shellcheck disable=SC2086  # GARGS: Godot's own flags (a window size), split on purpose
        "$G" --quit-after 3600 ${GARGS:-} --path "$P" -- --data="$ROOT/data/core" --cache="$ABUILD/kit_cache" --shot="$png" "$@" >"$log" 2>&1 || true
        local why=""
        grep -q "^kit_app: shot $png [0-9]*x[0-9]*$" "$log" || why="no 'kit_app: shot' line"
        [[ -z "$why" && ! -s "$png" ]] && why="no PNG"
        [[ -z "$why" ]] && grep -qE '^(ERROR|SCRIPT ERROR)|kit_app: ERROR|^KitBuilder:' "$log" && why="ERROR lines in the log"
        if [[ -z "$why" ]]; then
            colours="$(python3 - "$png" <<'PY'
import struct, sys, zlib
data = open(sys.argv[1], "rb").read()
w, h, depth, ctype = struct.unpack(">IIBB", data[16:26])
idat, i = b"", 8
while i < len(data):
    n, kind = struct.unpack(">I4s", data[i:i + 8]); i += 8
    if kind == b"IDAT": idat += data[i:i + n]
    i += n + 4
raw, bpp = zlib.decompress(idat), {2: 3, 6: 4}[ctype]
stride, rows, prev = w * bpp, [], bytearray(w * bpp)
for y in range(h):   # undo the PNG row filters
    f, line, cur = raw[y * (stride + 1)], raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)], bytearray(stride)
    for x in range(stride):
        a = cur[x - bpp] if x >= bpp else 0
        b, c = prev[x], prev[x - bpp] if x >= bpp else 0
        p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        pred = [0, a, b, (a + b) // 2, a if pa <= pb and pa <= pc else (b if pb <= pc else c)][f]
        cur[x] = (line[x] + pred) & 255
    rows.append(cur); prev = cur
seen = {bytes(rows[y * h // 9][x * w // 9 * bpp:x * w // 9 * bpp + 3]) for y in range(1, 9) for x in range(1, 9)}
print(len(seen))
PY
)"
            [[ "${colours:-0}" -ge 4 ]] || why="the PNG is nearly flat (${colours:-?} colours in 64 samples)"
        fi
        if [[ -n "$why" ]]; then
            grep -v 'does not exist; using its tint' "$log" | tail -30 || true
            echo "FAILED kit_app $name: $why"
            bad=1
        else
            echo "kit_app $name: OK ($(grep '^kit_app: shot' "$log" | sed 's/.* //'), $colours colours in 64 samples)"
        fi
    }
    shot wall --kit=core:wood_wall
    shot plan --plan=core:hamlet_crossroads --style=core:plain_timber
    shot layout --layout=core:town_grown --seed=3 --site='{"roads":[180,90,290],"river":{"points":[[165,0],[176,66],[163,132],[181,220]],"width":12}}'
    # the full window (docs/app.md "The window"): every panel, the dock's thumbnails rendered first, at the reference size
    GARGS="--resolution 1906x1068" shot panel --kit=core:bandit_banner --panel
    # startup (docs/app.md "Threading"): over Tapestry's kits with an empty cache the first frame must come within 3 s of
    # Godot's start (no kit is built on the main thread), then the open kit; the window shot after the dock's visible
    # thumbnails. Skipped when there is no Tapestry checkout beside this one (TAPESTRY_KIT= overrides).
    T="${TAPESTRY_KIT:-$(cd "$ROOT/.." && pwd)/tapestry/mods/core/kit}"
    if [[ -d "$T" ]]; then
        rm -rf "$OUT/startup_cache"
        "$G" --quit-after 3600 --resolution 1906x1068 --path "$P" -- --data="$ROOT/data/core" --data="$T" --cache="$OUT/startup_cache" \
            --kit=core:bandit_banner --panel --shot="$OUT/startup.png" >"$OUT/startup.log" 2>&1 || true
        ff="$(sed -n 's/^kit_app: first frame \([0-9]*\) ms$/\1/p' "$OUT/startup.log" | head -1)"
        kr="$(sed -n 's/^kit_app: kit ready core:bandit_banner \([0-9]*\) ms$/\1/p' "$OUT/startup.log" | head -1)"
        thumbs="$(ls "$OUT/startup_cache/thumbs" 2>/dev/null | wc -l | tr -d ' ')"
        why=""
        [[ -n "$ff" ]] || why="no 'kit_app: first frame' line"
        [[ -z "$why" && "$ff" -ge 3000 ]] && why="first frame at $ff ms (limit 3000)"
        [[ -z "$why" && -z "$kr" ]] && why="the kit never became ready"
        [[ -z "$why" ]] && ! grep -q '^kit_app: shot ' "$OUT/startup.log" && why="no shot line"
        [[ -z "$why" ]] && grep -qE '^(ERROR|SCRIPT ERROR)|kit_app: ERROR|^KitBuilder:|leaked' "$OUT/startup.log" && why="ERROR / leak lines in the log"
        if [[ -z "$why" ]]; then echo "kit_app startup: OK (first frame $ff ms, kit ready $kr ms, $thumbs thumbnails built of $(grep -c '' <(ls "$T/kits")) Tapestry kits)"
        else echo "FAILED kit_app startup: $why"; tail -10 "$OUT/startup.log"; bad=1; fi
    else echo "kit_app startup: SKIPPED (no $T)"; fi
    # the Move and Rotate drags, sent as mouse events (judged by the app's own line)
    "$G" --quit-after 3600 --resolution 1906x1068 --path "$P" -- --data="$ROOT/data/core" --cache="$ABUILD/kit_cache" --kit=core:bandit_banner --check-drag \
        >"$OUT/drag.log" 2>&1 || true
    if grep -q '^kit_app: drag check OK$' "$OUT/drag.log"; then echo "kit_app drag: OK ($(grep 'drag check: moved' "$OUT/drag.log" | sed 's/^kit_app: drag check: //'))"
    else echo "FAILED kit_app drag"; grep 'drag check\|ERROR' "$OUT/drag.log" | tail -5; bad=1; fi
    # the MCP server, driven through its real stdio transport (judged by its RESULT line, not its exit code)
    mcp_out="$("$ROOT/bin/app.sh" --mcp-check 2>&1 || true)"
    if grep -q 'RESULT: OK' <<<"$mcp_out"; then echo "kit_app mcp: $(grep 'RESULT:' <<<"$mcp_out" | tail -1)"
    else echo "kit_app mcp: FAILED"; tail -15 <<<"$mcp_out"; bad=1; fi
    cp "$ABUILD/project.godot.keep" "$P/project.godot"
    exit $bad
fi

if [[ "${1:-}" == "godot" ]]; then
    shift
    GBUILD="$ROOT/build-godot"
    cmake -S "$ROOT" -B "$GBUILD" -DCMAKE_BUILD_TYPE=Release -DKITBASH_GODOT=ON >/dev/null
    cmake --build "$GBUILD" --target kitbash_godot -j "$JOBS"
    [[ "${1:-}" == "--test" ]] || exit 0
    G="${GODOT:-$HOME/Applications/Godot.app/Contents/MacOS/Godot}"
    HUMAN="${KITBASH_HUMAN_KIT:-$ROOT/../tapestry/mods/core/kit}"
    # the async model check loads 50 built kits from here when it has them (else copies of the kits it builds)
    GLBS="${KITBASH_GLBS:-$ROOT/../tapestry/game/project/assets/kit/human}"
    glbs=(); [[ -d "$GLBS" ]] && glbs=(--glbs "$GLBS")
    [[ -x "$G" ]] || { echo "FAILED: no Godot at $G (set GODOT)"; exit 1; }
    [[ -d "$HUMAN/kit_materials" ]] || { echo "FAILED: no kit_materials under $HUMAN (set KITBASH_HUMAN_KIT)"; exit 1; }
    P="$ROOT/godot/tests/check"
    cp "$P/project.godot" "$GBUILD/project.godot.keep"   # Godot rewrites it when it runs
    modes=(--headless); [[ "${2:-}" == "--render" ]] && modes+=("")
    bad=0
    # Godot exits 0 even when the extension fails to load: only the check's own RESULT line counts.
    "$G" --headless --path "$P" --import >"$GBUILD/import.log" 2>&1 || true   # writes .godot/extension_list.cfg
    for mode in "${modes[@]}"; do
        out="$("$G" --quit-after 3600 $mode --path "$P" -- --data "$ROOT/data/core" --data "$HUMAN" --out "$GBUILD/check_out" "${glbs[@]}" 2>&1)" || true
        line="$(printf '%s\n' "$out" | grep -E '^kit_runtime_check: RESULT: ' | tail -1 || true)"
        n="$(printf '%s' "$line" | sed -nE 's/^kit_runtime_check: RESULT: OK \(([0-9]+) passed, 0 failed\)$/\1/p')"
        if [[ -z "$n" || "$n" -eq 0 ]]; then
            printf '%s\n' "$out" | grep -v 'does not exist; using its tint'
            echo "FAILED kit_runtime_check ${mode:-windowed}: ${line:-no RESULT line}"
            bad=1
        else
            echo "kit_runtime_check ${mode:-windowed}: ${line#kit_runtime_check: }"
        fi
    done
    cp "$GBUILD/project.godot.keep" "$P/project.godot"
    exit $bad
fi

cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j "$JOBS"

[[ "${1:-}" == "--test" ]] || exit 0

bad=0
for src in "$ROOT"/tests/*_tests.cpp; do
    name="$(basename "$src" .cpp)"
    out="$("$BUILD/$name" 2>&1)" && code=0 || code=$?
    line="$(printf '%s\n' "$out" | grep -E '^RESULT: ' | tail -1 || true)"
    n="$(printf '%s' "$line" | sed -nE 's/^RESULT: OK \(([0-9]+) passed, 0 failed\)$/\1/p')"
    if [[ $code -ne 0 || -z "$n" || "$n" -eq 0 ]]; then
        printf '%s\n' "$out"
        echo "FAILED $name (exit $code): ${line:-no RESULT line}"
        bad=1
    else
        echo "$name: $line"
    fi
done
exit $bad
