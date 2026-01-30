#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "Usage: $0 /path/to/graph.{bin,txt}" >&2
  exit 1
fi

graph_path="$1"

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root_dir="$(cd "$script_dir/.." && pwd)"
build_dir="$root_dir/build"

csv_out="$build_dir/interval_stats.csv"
png_out="$build_dir/interval_stats.png"

if [[ ! -e "$graph_path" ]]; then
  echo "Graph not found: $graph_path" >&2
  exit 1
fi

if [[ ! -f "$build_dir/CMakeCache.txt" ]]; then
  cmake -S "$root_dir" -B "$build_dir"
fi

cmake --build "$build_dir" --target interval_stats -j

bin="$build_dir/interval_stats"
if [[ ! -x "$bin" ]]; then
  if [[ -x "$build_dir/examples/interval_stats" ]]; then
    bin="$build_dir/examples/interval_stats"
  elif [[ -x "$build_dir/examples/interval_stats/interval_stats" ]]; then
    bin="$build_dir/examples/interval_stats/interval_stats"
  else
    echo "Binary not found after build: $bin" >&2
    echo "Searched: $build_dir/examples/interval_stats and $build_dir/examples/interval_stats/interval_stats" >&2
    exit 1
  fi
fi

"$bin" --dataset "$graph_path" --out_csv "$csv_out"
python3 "$script_dir/plot_interval_stats.py" "$csv_out" --out "$png_out"

echo "CSV: $csv_out"
echo "PNG: $png_out"
