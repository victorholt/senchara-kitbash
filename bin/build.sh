#!/usr/bin/env bash
# build.sh [--test] -- configure + build into build/; --test then runs every tests/*_tests.cpp executable.
# build.sh godot [--test] [--render] -- the GDExtension (KITBASH_GODOT=ON) into build-godot/, the .dylib into
# godot/tests/check/bin/; --test runs the check project headless, --render also windowed (the shaders compile only
# under a real renderer). Env: GODOT (the editor binary), KITBASH_HUMAN_KIT (Tapestry's mods/core/kit, a data dir
# with real PNGs; default: the sibling checkout ../tapestry).
# A test passes only when it prints `RESULT: OK (N passed, 0 failed)` with N > 0: the count is read, not just the exit
# code, so a test that judged nothing fails.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

if [[ "${1:-}" == "godot" ]]; then
    shift
    GBUILD="$ROOT/build-godot"
    cmake -S "$ROOT" -B "$GBUILD" -DCMAKE_BUILD_TYPE=Release -DKITBASH_GODOT=ON >/dev/null
    cmake --build "$GBUILD" --target kitbash_godot -j "$JOBS"
    [[ "${1:-}" == "--test" ]] || exit 0
    G="${GODOT:-$HOME/Applications/Godot.app/Contents/MacOS/Godot}"
    HUMAN="${KITBASH_HUMAN_KIT:-$ROOT/../tapestry/mods/core/kit}"
    [[ -x "$G" ]] || { echo "FAILED: no Godot at $G (set GODOT)"; exit 1; }
    [[ -d "$HUMAN/kit_materials" ]] || { echo "FAILED: no kit_materials under $HUMAN (set KITBASH_HUMAN_KIT)"; exit 1; }
    P="$ROOT/godot/tests/check"
    cp "$P/project.godot" "$GBUILD/project.godot.keep"   # Godot rewrites it when it runs
    modes=(--headless); [[ "${2:-}" == "--render" ]] && modes+=("")
    bad=0
    # Godot exits 0 even when the extension fails to load: only the check's own RESULT line counts.
    "$G" --headless --path "$P" --import >"$GBUILD/import.log" 2>&1 || true   # writes .godot/extension_list.cfg
    for mode in "${modes[@]}"; do
        out="$("$G" $mode --path "$P" -- --data "$ROOT/data/core" --data "$HUMAN" --out "$GBUILD/check_out" 2>&1)" || true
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
