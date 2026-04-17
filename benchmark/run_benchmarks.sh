#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

# ---- Refresh sudo credentials (needed for interval graph data) ----
sudo -v
# Keep sudo alive in background for long-running benchmarks
while true; do sudo -n true; sleep 50; done 2>/dev/null &
SUDO_KEEPALIVE_PID=$!
trap 'kill $SUDO_KEEPALIVE_PID 2>/dev/null' EXIT

# ---- Build all targets ----
echo "=== Building all targets ==="
mkdir -p "$PROJECT_DIR/build"
cd "$PROJECT_DIR/build"
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . -j"$(nproc)" --target \
    ts_range \
    temporal_bfs temporal_pagerank temporal_sssp temporal_cc bench_temporal_kcore bench_temporal_kcore_hb \
    interval_bfs interval_pagerank interval_sssp interval_cc interval_kcore \
    static_bfs static_pagerank static_sssp static_cc static_kcore static_kcore_hb
echo "=== Build complete ==="
echo ""

# ---- Configuration ----
TIMESTAMP_BIN_DIR=/data/yliu908/graph/temporal/timestamp_graphs
TIMESTAMP_GRAPHS=(
    # btc_stream_unweighted.bin
    # ethereum.bin
    # ia-online-ads-criteo-attrs.bin
    ia-online-ads-criteo.bin
    soc-bitcoin.bin
)

INTERVAL_BIN_DIR=/data/xding9001/temporal/binary/interval_graphs
INTERVAL_GRAPHS=(
    africa.bin
    # antarctica.bin
    # australia-oceania.bin
    # central-america.bin
    # north-america.bin
    # south-america.bin
    wikipedia.bin
)

# Timestamp graphs converted to interval format (stored alongside timestamp graphs)
CONVERTED_INTERVAL_BIN_DIR=/data/yliu908/graph/temporal
CONVERTED_INTERVAL_GRAPHS=(
    ia-online-ads-criteo.bin
    soc-bitcoin.bin
)

BUILD_DIR="$PROJECT_DIR/build/benchmark"

# Timestamp online algorithms
TIMESTAMP_ONLINE_BIN=(temporal_bfs bench_temporal_kcore_hb)
TIMESTAMP_ONLINE_NAMES=(bfs kcore_hb)
# Commented out: temporal_pagerank temporal_sssp temporal_cc
# Commented out (filter-based): bench_temporal_kcore

# Interval online algorithms
INTERVAL_ONLINE_BIN=(interval_bfs bench_temporal_kcore_hb)
INTERVAL_ONLINE_NAMES=(bfs kcore_hb)
# Commented out: interval_cc
# Commented out (filter-based): interval_kcore

# Static baseline algorithms (pre-extract then run)
STATIC_BIN=(static_bfs static_kcore_hb)
STATIC_NAMES=(bfs kcore_hb)
# Commented out (filter-based): static_kcore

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
WARMUP=${WARMUP:-1}
# BFS multi-source config (static & temporal pick the SAME sources from this seed)
BFS_NUM_SOURCES=${BFS_NUM_SOURCES:-7}
BFS_TOP_SOURCES=${BFS_TOP_SOURCES:-5}
BFS_SOURCE_SEED=${BFS_SOURCE_SEED:-42}
NUM_THREADS=${NUM_THREADS:-224}
LOG_DIR=${LOG_DIR:-"$SCRIPT_DIR/results"}
RUN_TAG=${RUN_TAG:-"$(date +%Y%m%d_%H%M%S)"}
CSV_FILE=${CSV_FILE:-"${LOG_DIR}/benchmark_results_${RUN_TAG}.csv"}
TS_RANGE_BIN="${BUILD_DIR}/ts_range"

mkdir -p "$LOG_DIR"

export OMP_NUM_THREADS=$NUM_THREADS
export PARLAY_NUM_THREADS=$NUM_THREADS

# CSV header: mode is "temporal" or "static"
echo "graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,extract_s,load_s,num_vertices,num_edges,extra_info" > "$CSV_FILE"

echo "=== Temporal Graph Algorithm Benchmarks ==="
echo "threads=$NUM_THREADS  rounds=$ROUNDS  warmup=$WARMUP"
echo "bfs: num_sources=$BFS_NUM_SOURCES top=$BFS_TOP_SOURCES seed=$BFS_SOURCE_SEED"
echo "windows: ${WINDOWS[*]}"
echo "log_dir=$LOG_DIR  csv=$CSV_FILE"
echo ""

# ts_range binary
if [[ ! -x "$TS_RANGE_BIN" ]]; then
    echo "ERROR: ts_range binary not found at $TS_RANGE_BIN"
    echo "Build it: cd build && cmake .. && make ts_range"
    exit 1
fi

run_algo() {
    local exe="$1" algo_name="$2" mode="$3" graph_name="$4" window_label="$5"
    local ts_start="$6" ts_end="$7" n_vert="$8" n_edges="$9" input_path="${10}" graph_type="${11}" format="${12}" needs_sudo="${13}"
    shift 13
    local log_file="${LOG_DIR}/${graph_name}_${mode}_${algo_name}_${window_label}.log"

    if [[ ! -x "$exe" ]]; then
        echo "    [SKIP] $(basename "$exe"): binary not found"
        return
    fi

    echo -n "    ${mode}/${algo_name} ... "

    local args=(
        --input="$input_path"
        --format="$format"
        --graph_type="$graph_type"
        --ts_start="$ts_start"
        --ts_end="$ts_end"
        --rounds="$ROUNDS"
        --warmup_rounds="$WARMUP"
        --bidirectional=true
    )

    if [[ "$algo_name" == "bfs" ]]; then
        # BFS: pick BFS_NUM_SOURCES sources deterministically from BFS_SOURCE_SEED,
        # average over the BFS_TOP_SOURCES with the largest reached count.
        # The same (seed, num) yields the SAME sources for static / temporal /
        # interval binaries (they all use G.num_vertices() before extraction).
        args+=(
            --num_sources="$BFS_NUM_SOURCES"
            --top_sources="$BFS_TOP_SOURCES"
            --source_seed="$BFS_SOURCE_SEED"
        )
    elif [[ "$algo_name" == "sssp" ]]; then
        args+=(--source=0)
    fi
    if [[ "$algo_name" == "pagerank" ]]; then
        args+=(--max_iters=20)
    fi

    local cmd=("$exe" "${args[@]}")
    if [[ "$needs_sudo" == "true" ]]; then
        cmd=(sudo "${cmd[@]}")
    fi

    if "${cmd[@]}" > "$log_file" 2>&1; then
        local avg_time load_s extract_s extra
        avg_time=$(grep -oP 'avg_time_s=\K[0-9.e+-]+' "$log_file" | tail -1 || echo "N/A")
        load_s=$(grep -oP 'load_s=\K[0-9.e+-]+' "$log_file" | head -1 || echo "N/A")
        extract_s=$(grep -oP 'extract_s=\K[0-9.e+-]+' "$log_file" | tail -1 || echo "N/A")

        extra=""
        case "$algo_name" in
            bfs)      extra=$(grep -oP 'reached=\K[0-9]+' "$log_file" | tail -1 || true) ;;
            pagerank) extra=$(grep -oP 'converged_iters=\K[0-9]+' "$log_file" | tail -1 || true) ;;
            sssp)     extra=$(grep -oP 'reachable=\K[0-9]+' "$log_file" | tail -1 || true) ;;
            cc)       extra=$(grep -oP 'components=\K[0-9]+' "$log_file" | tail -1 || true) ;;
            kcore)    extra=$(grep -oP 'largest_core=\K[0-9]+' "$log_file" | tail -1 || true) ;;
        esac

        echo "avg=${avg_time}s  extract=${extract_s}s  ${extra:+($extra)}"
        echo "$graph_name,$algo_name,$mode,$window_label,$ts_start,$ts_end,$avg_time,$extract_s,$load_s,$n_vert,$n_edges,$extra" >> "$CSV_FILE"
    else
        echo "FAILED (see $log_file)"
        echo "$graph_name,$algo_name,$mode,$window_label,$ts_start,$ts_end,FAILED,,,,," >> "$CSV_FILE"
    fi
}

run_dataset_group() {
    local base_dir="$1" graph_type="$2" needs_sudo="$3" online_bin_name="$4" online_names_name="$5"
    shift 5
    local graphs=("$@")
    local -n ONLINE_BIN="$online_bin_name"
    local -n ONLINE_NAMES="$online_names_name"

for graph in "${graphs[@]}"; do
    graph_path="${base_dir}/${graph}"
    graph_name="${graph%.bin}"

    if [[ "$needs_sudo" == "true" ]]; then
        if ! sudo test -f "$graph_path"; then
            echo "[SKIP] $graph_path not found"
            continue
        fi
    elif [[ ! -f "$graph_path" ]]; then
        echo "[SKIP] $graph_path not found"
        continue
    fi

    echo "=========================================="
    echo "Graph: $graph_name"
    echo "=========================================="

    if [[ "$needs_sudo" == "true" ]]; then
        ts_info=$(sudo "$TS_RANGE_BIN" "$graph_path")
    else
        ts_info=$("$TS_RANGE_BIN" "$graph_path")
    fi
    read -r n_vert n_edges min_ts max_ts <<< "$ts_info"
    ts_span=$((max_ts - min_ts))

    echo "  n=$n_vert  edges=$n_edges  ts_range=[$min_ts, $max_ts]  span=$ts_span"
    echo "  graph_type=$graph_type  input=$graph_path"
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

        # Run online versions
        for i in "${!ONLINE_BIN[@]}"; do
            run_algo "${BUILD_DIR}/${ONLINE_BIN[$i]}" "${ONLINE_NAMES[$i]}" "temporal" \
                "$graph_name" "$window_label" "$ts_start" "$ts_end" "$n_vert" "$n_edges" \
                "$graph_path" "$graph_type" "bin" "$needs_sudo"
        done

        # Run static (pre-extracted) versions
        for i in "${!STATIC_BIN[@]}"; do
            run_algo "${BUILD_DIR}/${STATIC_BIN[$i]}" "${STATIC_NAMES[$i]}" "static" \
                "$graph_name" "$window_label" "$ts_start" "$ts_end" "$n_vert" "$n_edges" \
                "$graph_path" "$graph_type" "bin" "$needs_sudo"
        done

        echo ""
    done
done
}

run_dataset_group "$TIMESTAMP_BIN_DIR" "timestamp" "false" TIMESTAMP_ONLINE_BIN TIMESTAMP_ONLINE_NAMES "${TIMESTAMP_GRAPHS[@]}"
run_dataset_group "$INTERVAL_BIN_DIR" "interval" "false" INTERVAL_ONLINE_BIN INTERVAL_ONLINE_NAMES "${INTERVAL_GRAPHS[@]}"
run_dataset_group "$CONVERTED_INTERVAL_BIN_DIR" "interval" "false" INTERVAL_ONLINE_BIN INTERVAL_ONLINE_NAMES "${CONVERTED_INTERVAL_GRAPHS[@]}"

echo "=== Done. Results in $CSV_FILE ==="
