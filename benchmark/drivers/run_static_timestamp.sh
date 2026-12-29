#!/usr/bin/env bash
# Standalone runner: static baselines (static_bfs, static_kcore) on the
# two timestamp graphs in TIMESTAMP_BIN_DIR. Mirrors run_benchmarks.sh's
# config but only touches the static binaries — does NOT load or run any
# interval data.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

# ---- Build only the static targets we need ----
echo "=== Building static targets ==="
mkdir -p "$PROJECT_DIR/build"
cd "$PROJECT_DIR/build"
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . -j"$(nproc)" --target ts_range static_bfs static_kcore
echo "=== Build complete ==="
echo ""

# ---- Configuration (kept in sync with run_benchmarks.sh) ----
TIMESTAMP_BIN_DIR=/data/yliu908/graph/temporal/timestamp_graphs
TIMESTAMP_GRAPHS=(
    ia-online-ads-criteo.bin
    soc-bitcoin.bin
)

BUILD_DIR="$PROJECT_DIR/build/benchmark"

STATIC_BIN=(static_bfs static_kcore)
STATIC_NAMES=(bfs kcore)

WINDOWS=(
    "0,25"
    "25,50"
    "50,75"
    "75,100"
    "0,50"
    "50,100"
    "0,100"
)

ROUNDS=${ROUNDS:-3}
WARMUP=${WARMUP:-1}
BFS_NUM_SOURCES=${BFS_NUM_SOURCES:-7}
BFS_TOP_SOURCES=${BFS_TOP_SOURCES:-5}
BFS_SOURCE_SEED=${BFS_SOURCE_SEED:-42}
NUM_THREADS=${NUM_THREADS:-224}
LOG_DIR=${LOG_DIR:-"$SCRIPT_DIR/results"}
RUN_TAG=${RUN_TAG:-"static_ts_$(date +%Y%m%d_%H%M%S)"}
CSV_FILE=${CSV_FILE:-"${LOG_DIR}/benchmark_results_${RUN_TAG}.csv"}
TS_RANGE_BIN="${BUILD_DIR}/ts_range"

mkdir -p "$LOG_DIR"

export OMP_NUM_THREADS=$NUM_THREADS
export PARLAY_NUM_THREADS=$NUM_THREADS

echo "graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,extract_s,load_s,num_vertices,num_edges,extra_info" > "$CSV_FILE"

echo "=== Static-only Timestamp Benchmarks ==="
echo "threads=$NUM_THREADS  rounds=$ROUNDS  warmup=$WARMUP"
echo "bfs: num_sources=$BFS_NUM_SOURCES top=$BFS_TOP_SOURCES seed=$BFS_SOURCE_SEED"
echo "windows: ${WINDOWS[*]}"
echo "log_dir=$LOG_DIR  csv=$CSV_FILE"
echo ""

if [[ ! -x "$TS_RANGE_BIN" ]]; then
    echo "ERROR: ts_range binary not found at $TS_RANGE_BIN"
    exit 1
fi

run_static() {
    local exe="$1" algo_name="$2" graph_name="$3" window_label="$4"
    local ts_start="$5" ts_end="$6" n_vert="$7" n_edges="$8" input_path="$9"
    local log_file="${LOG_DIR}/${graph_name}_static_${algo_name}_${window_label}.log"

    if [[ ! -x "$exe" ]]; then
        echo "    [SKIP] $(basename "$exe"): binary not found"
        return
    fi

    echo -n "    static/${algo_name} ... "

    local args=(
        --input="$input_path"
        --format=bin
        --graph_type=timestamp
        --ts_start="$ts_start"
        --ts_end="$ts_end"
        --rounds="$ROUNDS"
        --warmup_rounds="$WARMUP"
        --bidirectional=true
    )

    if [[ "$algo_name" == "bfs" ]]; then
        args+=(
            --num_sources="$BFS_NUM_SOURCES"
            --top_sources="$BFS_TOP_SOURCES"
            --source_seed="$BFS_SOURCE_SEED"
        )
    fi

    if "$exe" "${args[@]}" > "$log_file" 2>&1; then
        local avg_time load_s extract_s extra
        avg_time=$(grep -oP 'avg_time_s=\K[0-9.e+-]+' "$log_file" | tail -1 || echo "N/A")
        load_s=$(grep -oP 'load_s=\K[0-9.e+-]+' "$log_file" | head -1 || echo "N/A")
        extract_s=$(grep -oP 'extract_s=\K[0-9.e+-]+' "$log_file" | tail -1 || echo "N/A")

        extra=""
        case "$algo_name" in
            bfs)   extra=$(grep -oP 'reached=\K[0-9]+' "$log_file" | tail -1 || true) ;;
            kcore) extra=$(grep -oP 'largest_core=\K[0-9]+' "$log_file" | tail -1 || true) ;;
        esac

        echo "avg=${avg_time}s  extract=${extract_s}s  ${extra:+($extra)}"
        echo "$graph_name,$algo_name,static,$window_label,$ts_start,$ts_end,$avg_time,$extract_s,$load_s,$n_vert,$n_edges,$extra" >> "$CSV_FILE"
    else
        echo "FAILED (see $log_file)"
        echo "$graph_name,$algo_name,static,$window_label,$ts_start,$ts_end,FAILED,,,,," >> "$CSV_FILE"
    fi
}

for graph in "${TIMESTAMP_GRAPHS[@]}"; do
    graph_path="${TIMESTAMP_BIN_DIR}/${graph}"
    graph_name="${graph%.bin}"

    if [[ ! -f "$graph_path" ]]; then
        echo "[SKIP] $graph_path not found"
        continue
    fi

    echo "=========================================="
    echo "Graph: $graph_name"
    echo "=========================================="

    ts_info=$("$TS_RANGE_BIN" "$graph_path")
    read -r n_vert n_edges min_ts max_ts <<< "$ts_info"
    ts_span=$((max_ts - min_ts))

    echo "  n=$n_vert  edges=$n_edges  ts_range=[$min_ts, $max_ts]  span=$ts_span"
    echo ""

    for window in "${WINDOWS[@]}"; do
        IFS=',' read -r lo_pct hi_pct <<< "$window"
        window_label="${lo_pct}-${hi_pct}pct"

        if [[ "$ts_span" -eq 0 ]]; then
            ts_start=$min_ts
            ts_end=$max_ts
        else
            ts_start=$(( min_ts + ts_span * lo_pct / 100 ))
            ts_end=$(( min_ts + ts_span * hi_pct / 100 ))
        fi

        echo "  --- Window [$lo_pct%, $hi_pct%] => ts=[$ts_start, $ts_end] ---"

        for i in "${!STATIC_BIN[@]}"; do
            run_static "${BUILD_DIR}/${STATIC_BIN[$i]}" "${STATIC_NAMES[$i]}" \
                "$graph_name" "$window_label" "$ts_start" "$ts_end" \
                "$n_vert" "$n_edges" "$graph_path"
        done

        echo ""
    done
done

echo "=== Done. Results in $CSV_FILE ==="
