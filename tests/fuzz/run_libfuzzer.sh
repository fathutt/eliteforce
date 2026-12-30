#!/usr/bin/env bash
# Build and run clang libFuzzer + ASan/UBSan on all five DF3 format parsers
# (.dfw, .dfo, .dfm, .dfl, .dfscript) (AUD-08).
#
# Usage:
#   tests/fuzz/run_libfuzzer.sh [seconds_per_target] [target_filter]
# Example:
#   tests/fuzz/run_libfuzzer.sh 30
#   tests/fuzz/run_libfuzzer.sh 60 dfw

set -euo pipefail

SECONDS_PER_TARGET="${1:-15}"
FILTER="${2:-all}"

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT_DIR="$(mktemp -d "${TMPDIR:-/tmp}/df3-libfuzzer-XXXXXX")"
trap 'rm -rf "$OUT_DIR"' EXIT

if ! command -v clang++ >/dev/null 2>&1; then
    echo "error: clang++ is required for libFuzzer runs" >&2
    exit 2
fi

COMMON_FLAGS=(
    -std=c++20 -O1 -g
    -Wall -Wextra -Werror
    -fsanitize=fuzzer,address,undefined
    -fno-sanitize-recover=all
    "-I$ROOT" "-I$ROOT/src"
)

build_and_run() {
    local name="$1"
    shift
    if [ "$FILTER" != "all" ] && [ "$FILTER" != "$name" ]; then
        return 0
    fi
    local bin="$OUT_DIR/fuzz_$name"
    local work_corpus="$OUT_DIR/corpus_$name"
    local art_dir="$OUT_DIR/artifacts_$name"
    mkdir -p "$work_corpus" "$art_dir"
    cp "$ROOT/tests/fuzz/corpus/$name/"* "$work_corpus/"

    echo "=== building fuzz_$name ==="
    clang++ "${COMMON_FLAGS[@]}" "$@" -o "$bin"

    echo "=== running fuzz_$name (${SECONDS_PER_TARGET}s) ==="
    ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
    UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
    "$bin" "$work_corpus" \
        -artifact_prefix="$art_dir/" \
        -max_total_time="$SECONDS_PER_TARGET" \
        -rss_limit_mb=512 \
        -max_len=16384 \
        -print_final_stats=1
}

build_and_run dfw \
    "$ROOT/tests/fuzz/fuzz_dfw.cpp" \
    "$ROOT/src/asset/dfw.cpp"

build_and_run dfo \
    "$ROOT/tests/fuzz/fuzz_dfo.cpp" \
    "$ROOT/src/asset/dfo.cpp" \
    "$ROOT/src/asset/dfo_df3.cpp" \
    "$ROOT/src/asset/dfo_anim.cpp"

build_and_run dfm \
    "$ROOT/tests/fuzz/fuzz_dfm.cpp" \
    "$ROOT/src/asset/dfm.cpp" \
    "$ROOT/src/core/dfscript.cpp" \
    "$ROOT/src/core/dfm_load.cpp"

build_and_run dfl \
    "$ROOT/tests/fuzz/fuzz_dfl.cpp" \
    "$ROOT/src/asset/dfl.cpp"

build_and_run dfscript \
    "$ROOT/tests/fuzz/fuzz_dfscript.cpp" \
    "$ROOT/src/core/dfscript.cpp" \
    "$ROOT/tools/migrate/dfscript_code.cpp"

echo "ALL LIBFUZZER TARGETS PASSED"
