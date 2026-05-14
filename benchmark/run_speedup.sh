#!/usr/bin/env bash
# Sequential-vs-parallel speedup probe.
#
# Picks a small fixed set of (graph, window, algo, mode) configurations and
# runs each one twice — once with PARLAY_NUM_THREADS=1 (sequential) and once
# with PARLAY_NUM_THREADS=$PARALLEL_THREADS — emitting one CSV row per config
# with seq_time, par_time, and self-relative speedup. Reuses the binaries
# built by run_benchmarks.sh.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

# ---- Paths ----
TIMESTAMP_BIN_DIR=/data/xding9001/GraphTide/signal_graphs
INTERVAL_BIN_DIR=/data/xding9001/GraphTide/update_graphs
BUILD_DIR="$PROJECT_DIR/build/benchmark"
TS_RANGE_BIN="$BUILD_DIR/ts_range"

# ---- Configuration: small representative set; edit to taste ----
TIMESTAMP_GRAPHS=(
    bluesky.bin
    flight_opensky.bin
)
INTERVAL_GRAPHS=(
    africa.bin
)

# Range-query windows for timestamp graphs ("lo_pct,hi_pct").
TS_WINDOWS=(
    "50,100"
)

# Single-point query positions for interval graphs (% of [min_ts, max_ts]).
IV_QUERY_PCTS=(30 90)

# Algorithms to probe (must match the binaries built by run_benchmarks.sh).
ALGOS=(bfs kcore_hb)
# Modes to probe (binaries are named ${mode}_${algo}, e.g. temporal_bfs).
# Order matters: static runs first so its log can supply window_edges
# (which the temporal binary doesn't print) to the temporal row.
MODES=(static temporal)

# ---- Run config ----
PARALLEL_THREADS=${PARALLEL_THREADS:-224}
ROUNDS=${ROUNDS:-3}
WARMUP=${WARMUP:-1}
BFS_NUM_SOURCES=${BFS_NUM_SOURCES:-7}
BFS_TOP_SOURCES=${BFS_TOP_SOURCES:-5}
BFS_SOURCE_SEED=${BFS_SOURCE_SEED:-42}

LOG_DIR=${LOG_DIR:-"$SCRIPT_DIR/results/speedup_$(date +%Y%m%d_%H%M%S)"}
mkdir -p "$LOG_DIR"
CSV_FILE="$LOG_DIR/speedup.csv"

if [[ ! -x "$TS_RANGE_BIN" ]]; then
    echo "ERROR: ts_range binary not found at $TS_RANGE_BIN"
    echo "Build it first: cd build && cmake .. && make ts_range"
    exit 1
fi

echo "graph,graph_type,algorithm,mode,window_pct,ts_start,ts_end,num_edges,window_edges,reached,seq_time_s,par_time_s,speedup,par_threads" > "$CSV_FILE"

echo "=== Speedup probe ==="
echo "rounds=$ROUNDS warmup=$WARMUP par_threads=$PARALLEL_THREADS"
echo "timestamp graphs: ${TIMESTAMP_GRAPHS[*]:-<none>}  windows: ${TS_WINDOWS[*]}"
echo "interval graphs:  ${INTERVAL_GRAPHS[*]:-<none>}  query_pcts: ${IV_QUERY_PCTS[*]}"
echo "algos: ${ALGOS[*]}  modes: ${MODES[*]}"
echo "log_dir=$LOG_DIR  csv=$CSV_FILE"
echo ""

# Run one (exe, args) under a chosen thread count, return avg_time_s
# (or "FAILED" if the binary crashed).
run_one() {
    local exe="$1" algo="$2" mode="$3" graph_name="$4" graph_type="$5" \
          window_label="$6" ts_start="$7" ts_end="$8" graph_path="$9" threads="${10}"
    local log="$LOG_DIR/${graph_name}_${mode}_${algo}_${window_label}_t${threads}.log"

    local args=(
        --input="$graph_path"
        --format=bin
        --graph_type="$graph_type"
        --ts_start="$ts_start"
        --ts_end="$ts_end"
        --rounds="$ROUNDS"
        --warmup_rounds="$WARMUP"
        --bidirectional=true
    )
    if [[ "$algo" == "bfs" ]]; then
        args+=(
            --num_sources="$BFS_NUM_SOURCES"
            --top_sources="$BFS_TOP_SOURCES"
            --source_seed="$BFS_SOURCE_SEED"
        )
    fi

    if OMP_NUM_THREADS="$threads" PARLAY_NUM_THREADS="$threads" \
            "$exe" "${args[@]}" > "$log" 2>&1; then
        grep -oP 'avg_time_s=\K[0-9.e+-]+' "$log" | tail -1 || echo "N/A"
    else
        echo "FAILED"
    fi
}

run_config() {
    local graph_name="$1" graph_type="$2" graph_path="$3"
    local ts_s="$4" ts_e="$5" win_label="$6" n_edges="$7"

    if [[ "$ts_s" -eq "$ts_e" ]]; then
        echo "  --- Query [$win_label] => ts=$ts_s ---"
    else
        echo "  --- Window [$win_label] => ts=[$ts_s, $ts_e] ---"
    fi

    for algo in "${ALGOS[@]}"; do
        for mode in "${MODES[@]}"; do
            local exe="$BUILD_DIR/${mode}_${algo}"
            if [[ ! -x "$exe" ]]; then
                echo "    [skip] $(basename "$exe") not built"
                continue
            fi

            echo -n "    $mode/$algo  seq(t=1)..."
            local seq_t
            seq_t=$(run_one "$exe" "$algo" "$mode" "$graph_name" "$graph_type" \
                            "$win_label" "$ts_s" "$ts_e" "$graph_path" 1)
            echo -n " ${seq_t}s  par(t=$PARALLEL_THREADS)..."
            local par_t
            par_t=$(run_one "$exe" "$algo" "$mode" "$graph_name" "$graph_type" \
                            "$win_label" "$ts_s" "$ts_e" "$graph_path" "$PARALLEL_THREADS")
            echo -n " ${par_t}s"

            local speedup=""
            if [[ "$seq_t" =~ ^[0-9.eE+-]+$ ]] && [[ "$par_t" =~ ^[0-9.eE+-]+$ ]]; then
                speedup=$(awk -v s="$seq_t" -v p="$par_t" 'BEGIN{ if (p>0) printf "%.3f", s/p }')
                echo "  speedup=${speedup}x"
            else
                echo "  speedup=N/A"
            fi

            # Pull window_edges from the parallel log of THIS run; static prints
            # it, temporal doesn't, so for temporal fall back to the matching
            # static log (relies on MODES ordering: static before temporal).
            local par_log="$LOG_DIR/${graph_name}_${mode}_${algo}_${win_label}_t${PARALLEL_THREADS}.log"
            local window_edges=""
            if [[ -f "$par_log" ]]; then
                window_edges=$(grep -oP '\[query_info\] window_edges=\K[0-9]+' "$par_log" | head -1 || true)
            fi
            if [[ -z "$window_edges" && "$mode" == "temporal" ]]; then
                local static_log="$LOG_DIR/${graph_name}_static_${algo}_${win_label}_t${PARALLEL_THREADS}.log"
                if [[ -f "$static_log" ]]; then
                    window_edges=$(grep -oP '\[query_info\] window_edges=\K[0-9]+' "$static_log" | head -1 || true)
                fi
            fi

            # reached is BFS-only (printed by ReportTopKBfs); other algos get NA.
            local reached="NA"
            if [[ "$algo" == "bfs" && -f "$par_log" ]]; then
                reached=$(grep -oP 'reached=\K[0-9]+' "$par_log" | tail -1 || echo "")
            fi

            echo "$graph_name,$graph_type,$algo,$mode,$win_label,$ts_s,$ts_e,$n_edges,$window_edges,$reached,$seq_t,$par_t,$speedup,$PARALLEL_THREADS" >> "$CSV_FILE"
        done
    done
}

run_dataset() {
    local base_dir="$1" graph_type="$2"; shift 2
    local graphs=("$@")
    for g in "${graphs[@]}"; do
        local p="$base_dir/$g"
        local name="${g%.bin}"
        if [[ ! -f "$p" ]]; then
            echo "[skip] $p not found"
            continue
        fi

        echo "=========================================="
        echo "Graph: $name ($graph_type)"
        echo "=========================================="

        local ts_info n_vert n_edges min_ts max_ts ts_span
        ts_info=$("$TS_RANGE_BIN" "$p")
        read -r n_vert n_edges min_ts max_ts < <(printf '%s\n' "$ts_info" | tail -n1)
        ts_span=$((max_ts - min_ts))
        echo "  n=$n_vert  edges=$n_edges  ts=[$min_ts, $max_ts]  span=$ts_span"

        if [[ "$graph_type" == "interval" ]]; then
            for pct in "${IV_QUERY_PCTS[@]}"; do
                local q
                if [[ "$ts_span" -eq 0 ]]; then q=$min_ts
                else q=$(( min_ts + ts_span * pct / 100 )); fi
                run_config "$name" "$graph_type" "$p" "$q" "$q" "${pct}pct" "$n_edges"
            done
        else
            for win in "${TS_WINDOWS[@]}"; do
                IFS=',' read -r lo hi <<< "$win"
                local s e
                if [[ "$ts_span" -eq 0 ]]; then
                    s=$min_ts; e=$max_ts
                else
                    s=$(( min_ts + ts_span * lo / 100 ))
                    e=$(( min_ts + ts_span * hi / 100 ))
                fi
                run_config "$name" "$graph_type" "$p" "$s" "$e" "${lo}-${hi}pct" "$n_edges"
            done
        fi
        echo ""
    done
}

run_dataset "$TIMESTAMP_BIN_DIR" timestamp "${TIMESTAMP_GRAPHS[@]}"
run_dataset "$INTERVAL_BIN_DIR"  interval  "${INTERVAL_GRAPHS[@]}"

echo "=== Done. CSV: $CSV_FILE ==="
