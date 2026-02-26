#!/usr/bin/env bash
set -euo pipefail

# ---- Configuration ----
BIN_DIR=/data/yliu908/graph/temporal/timestamp_graphs/
GRAPHS=(
    btc_stream_unweighted.bin
    ethereum.bin
    ia-online-ads-criteo-attrs.bin
    ia-online-ads-criteo.bin
    soc-bitcoin.bin
)

BUILD_DIR="$(cd "$(dirname "$0")/../build/benchmark" && pwd)"
ALGORITHMS_BIN=(temporal_bfs temporal_pagerank temporal_sssp temporal_cc bench_temporal_kcore)
ALGORITHM_NAMES=(bfs pagerank sssp cc kcore)

# Time window percentiles: each entry is "lo_pct,hi_pct" (of the [min_ts, max_ts] range)
WINDOWS=(
    "0,25"      # first quarter
    "25,50"     # second quarter
    "50,75"     # third quarter
    "75,100"    # fourth quarter
    "0,50"      # first half
    "50,100"    # second half
    "0,100"     # full range
)

ROUNDS=${ROUNDS:-3}
NUM_THREADS=${NUM_THREADS:-224}
LOG_DIR=${LOG_DIR:-"$(dirname "$0")/results"}
CSV_FILE=${CSV_FILE:-"${LOG_DIR}/benchmark_results.csv"}
TS_RANGE_BIN="${BUILD_DIR}/ts_range"

mkdir -p "$LOG_DIR"

export OMP_NUM_THREADS=$NUM_THREADS
export PARLAY_NUM_THREADS=$NUM_THREADS

# write into the csv
echo "graph,algorithm,window_pct,ts_start,ts_end,avg_time_s,load_s,num_vertices,num_edges,extra_info" > "$CSV_FILE"

echo "=== Temporal Graph Algorithm Benchmarks ==="
echo "threads=$NUM_THREADS  rounds=$ROUNDS"
echo "windows: ${WINDOWS[*]}"
echo "log_dir=$LOG_DIR  csv=$CSV_FILE"
echo ""

# ts_range binary
if [[ ! -x "$TS_RANGE_BIN" ]]; then
    echo "ERROR: ts_range binary not found at $TS_RANGE_BIN"
    echo "Build it: cd build && cmake .. && make ts_range"
    exit 1
fi

for graph in "${GRAPHS[@]}"; do
    graph_path="${BIN_DIR}/${graph}"
    graph_name="${graph%.bin}"

    if [[ ! -f "$graph_path" ]]; then
        echo "[SKIP] $graph_path not found"
        continue
    fi

    echo "=========================================="
    echo "Graph: $graph_name"
    echo "=========================================="

    # timestamp range in each graph
    ts_info=$("$TS_RANGE_BIN" "$graph_path")
    read -r n_vert n_edges min_ts max_ts <<< "$ts_info"
    ts_span=$((max_ts - min_ts))

    echo "  n=$n_vert  edges=$n_edges  ts_range=[$min_ts, $max_ts]  span=$ts_span"
    echo ""

    for window in "${WINDOWS[@]}"; do
        IFS=',' read -r lo_pct hi_pct <<< "$window"
        window_label="${lo_pct}-${hi_pct}pct"

        # timestamps percentiles
        if [[ "$ts_span" -eq 0 ]]; then
            ts_start=$min_ts
            ts_end=$max_ts
        else
            ts_start=$(( min_ts + ts_span * lo_pct / 100 ))
            ts_end=$(( min_ts + ts_span * hi_pct / 100 ))
        fi

        echo "  --- Window [$lo_pct%, $hi_pct%] => ts=[$ts_start, $ts_end] ---"

        for i in "${!ALGORITHMS_BIN[@]}"; do
            algo_bin="${ALGORITHMS_BIN[$i]}"
            algo_name="${ALGORITHM_NAMES[$i]}"
            exe="${BUILD_DIR}/${algo_bin}"

            if [[ ! -x "$exe" ]]; then
                echo "    [SKIP] $algo_bin: binary not found"
                continue
            fi

            log_file="${LOG_DIR}/${graph_name}_${algo_name}_${window_label}.log"

            echo -n "    $algo_name ... "

            # Build command args
            args=(
                --input="$graph_path"
                --format=bin
                --ts_start="$ts_start"
                --ts_end="$ts_end"
                --rounds="$ROUNDS"
                --bidirectional=true
            )

            # BFS and SSSP source node: 0 as default
            if [[ "$algo_name" == "bfs" || "$algo_name" == "sssp" ]]; then
                args+=(--source=0)
            fi

            # PageRank max iterations: 20 as default
            if [[ "$algo_name" == "pagerank" ]]; then
                args+=(--max_iters=20)
            fi

            if "$exe" "${args[@]}" > "$log_file" 2>&1; then
                # Parse log 
                avg_time=$(grep -oP 'avg_time_s=\K[0-9.e+-]+' "$log_file" | tail -1 || echo "N/A")
                load_s=$(grep -oP 'load_s=\K[0-9.e+-]+' "$log_file" | head -1 || echo "N/A")

                extra=""
                case "$algo_name" in
                    bfs)      extra=$(grep -oP 'reached=\K[0-9]+' "$log_file" | tail -1 || true) ;;
                    pagerank) extra=$(grep -oP 'converged_iters=\K[0-9]+' "$log_file" | tail -1 || true) ;;
                    sssp)     extra=$(grep -oP 'reachable=\K[0-9]+' "$log_file" | tail -1 || true) ;;
                    cc)       extra=$(grep -oP 'components=\K[0-9]+' "$log_file" | tail -1 || true) ;;
                    kcore)    extra=$(grep -oP 'largest_core=\K[0-9]+' "$log_file" | tail -1 || true) ;;
                esac

                echo "avg=${avg_time}s  ${extra:+($extra)}"
                echo "$graph_name,$algo_name,$window_label,$ts_start,$ts_end,$avg_time,$load_s,$n_vert,$n_edges,$extra" >> "$CSV_FILE"
            else
                echo "FAILED (see $log_file)"
                echo "$graph_name,$algo_name,$window_label,$ts_start,$ts_end,FAILED,,,," >> "$CSV_FILE"
            fi
        done
        echo ""
    done
done

echo "=== All benchmarks complete ==="
echo "CSV results: $CSV_FILE"
echo "Detailed logs: $LOG_DIR/"
