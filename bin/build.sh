#!/usr/bin/env bash
# build.sh [--test] -- configure + build into build/; --test then runs every tests/*_tests.cpp executable.
# A test passes only when it prints `RESULT: OK (N passed, 0 failed)` with N > 0: the count is read, not just the exit
# code, so a test that judged nothing fails.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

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
