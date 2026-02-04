#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "Usage: $0 /path/to/output_dir" >&2
  exit 1
fi

out_dir="$1"
mkdir -p "$out_dir"

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root_dir="$(cd "$script_dir/.." && pwd)"
build_dir="$root_dir/build"

graphs_dir="/data/yliu908/graph/temporal/timestamp_graphs"
graphs_list_file="/home/yliu908/Dev/Temporal-Graph-Code/graphs.sh"

shopt -s nullglob

graph_paths=()
if [[ -f "$graphs_list_file" ]]; then
  # shellcheck disable=SC1090
  source "$graphs_list_file"
  if [[ -n "${BIN_DIR:-}" ]] && [[ "${GRAPHS+x}" == "x" ]] && [[ "${#GRAPHS[@]}" -gt 0 ]]; then
    for g in "${GRAPHS[@]}"; do
      graph_paths+=("${BIN_DIR%/}/$g")
    done
  fi
fi

if [[ "${#graph_paths[@]}" -eq 0 ]]; then
  if [[ ! -d "$graphs_dir" ]]; then
    echo "Graphs directory not found: $graphs_dir" >&2
    exit 1
  fi
  while IFS= read -r -d '' graph_path; do
    graph_paths+=("$graph_path")
  done < <(find "$graphs_dir" -maxdepth 1 -type f -print0)
fi

if [[ "${#graph_paths[@]}" -eq 0 ]]; then
  echo "No graph files found to process" >&2
  exit 1
fi

total="${#graph_paths[@]}"
idx=0

for graph_path in "${graph_paths[@]}"; do
  if [[ ! -f "$graph_path" ]]; then
    echo "Graph not found: $graph_path" >&2
    continue
  fi

  graph_name="$(basename "$graph_path")"
  base="${graph_name%.*}"

  idx=$((idx + 1))
  echo "[$idx/$total] Processing $graph_path"
  start_ts="$(date +%s)"

  "$script_dir/run_interval_stats.sh" "$graph_path"

  csv_src="$build_dir/interval_stats.csv"
  png_src="$build_dir/interval_stats.png"

  if [[ -f "$csv_src" ]]; then
    cp -f "$csv_src" "$out_dir/${base}.csv"
  else
    echo "Missing CSV for $graph_name" >&2
  fi

  if [[ -f "$png_src" ]]; then
    cp -f "$png_src" "$out_dir/${base}.png"
  else
    echo "Missing PNG for $graph_name" >&2
  fi

  end_ts="$(date +%s)"
  echo "[$idx/$total] Done in $((end_ts - start_ts))s"
done

echo "Outputs written to: $out_dir"
