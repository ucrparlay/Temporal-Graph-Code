#!/usr/bin/env bash
set -euo pipefail

mode="${1:-}"
case "$mode" in
    ""|memcheck) ;;
    *) echo "Usage: $0 [memcheck]" >&2; exit 2 ;;
esac

if [[ "$mode" == "memcheck" ]] && ! command -v valgrind >/dev/null 2>&1; then
    echo "Valgrind is required for memcheck." >&2
    exit 1
fi

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_dir="${BUILD_DIR:-$script_dir/build}"

cmake -S "$script_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_dir" --parallel "${BUILD_JOBS:-4}"

if [[ "$mode" == "memcheck" ]]; then
    valgrind --leak-check=full --error-exitcode=1 "$build_dir/tests/run_tests"
else
    (cd "$build_dir" && ctest --output-on-failure)
fi
