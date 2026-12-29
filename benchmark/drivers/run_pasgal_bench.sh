#!/usr/bin/env bash
# Standalone PASGAL BFS/SCC benchmark on three representative graphs:
#   copresence-Thiers13  (small contact graph  - quick sanity + cross-check)
#   llvm                 (directed dependency graph - meaningful SCC)
#   soc-youtube-growth   (large social graph - direction-optimizing BFS pays off)
#
# Per graph it runs four run_benchmarks invocations:
#   1. bfs  temporal+static, --bidirectional=true,  --static_bfs_impl=diropt
#   2. bfs  static only,     --bidirectional=true,  --static_bfs_impl=pasgal
#   3. scc  temporal+static, --bidirectional=false, --scc_impl=pasgal
#   4. scc  static only,     --bidirectional=false, --scc_impl=batched (cross-check)
# then prints a summary table: pasgal vs diropt BFS times + reached-count
# equivalence, and pasgal vs batched SCC times + component-count equivalence.
#
# Usage:  bash benchmark/run_pasgal_bench.sh
# Env:    GRAPHS="a b c"  ROUNDS=3  WARMUP=1  NUM_THREADS=224  SKIP_BUILD=1
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

BIN_DIR=${BIN_DIR:-/data/xding9001/GraphTide/signal_graphs}
GRAPHS_STR=${GRAPHS:-"copresence-Thiers13 llvm soc-youtube-growth"}
read -r -a GRAPHS <<< "$GRAPHS_STR"
WINDOWS=("0,25" "75,100" "50,100")
ROUNDS=${ROUNDS:-3}
WARMUP=${WARMUP:-1}
NUM_SOURCES=${NUM_SOURCES:-7}
TOP_SOURCES=${TOP_SOURCES:-5}
SOURCE_SEED=${SOURCE_SEED:-42}
NUM_THREADS=${NUM_THREADS:-224}

export OMP_NUM_THREADS=$NUM_THREADS
export PARLAY_NUM_THREADS=$NUM_THREADS

BENCH_BIN="$PROJECT_DIR/build/benchmark/run_benchmarks"
TS_RANGE_BIN="$PROJECT_DIR/build/benchmark/ts_range"
RUN_TAG=${RUN_TAG:-"$(date +%Y%m%d_%H%M%S)"}
LOG_DIR="$SCRIPT_DIR/results/pasgal_${RUN_TAG}"
mkdir -p "$LOG_DIR"
SUMMARY="$LOG_DIR/summary.txt"

# ---- build ----
if [[ "${SKIP_BUILD:-0}" != "1" ]]; then
    echo "=== Building ts_range + run_benchmarks ==="
    cmake -S "$PROJECT_DIR" -B "$PROJECT_DIR/build" -DCMAKE_BUILD_TYPE=Release \
        > "$LOG_DIR/cmake_configure.log" 2>&1 \
        || { echo "cmake configure FAILED, see $LOG_DIR/cmake_configure.log"; exit 1; }
    cmake --build "$PROJECT_DIR/build" -j"$(nproc)" --target ts_range run_benchmarks \
        > "$LOG_DIR/cmake_build.log" 2>&1 \
        || { echo "build FAILED, see $LOG_DIR/cmake_build.log"; tail -40 "$LOG_DIR/cmake_build.log"; exit 1; }
    echo "=== Build ok ==="
fi
[[ -x "$BENCH_BIN" ]]    || { echo "ERROR: $BENCH_BIN not found"; exit 1; }
[[ -x "$TS_RANGE_BIN" ]] || { echo "ERROR: $TS_RANGE_BIN not found"; exit 1; }

echo "graphs:  ${GRAPHS[*]}"
echo "windows: ${WINDOWS[*]}   rounds=$ROUNDS warmup=$WARMUP threads=$NUM_THREADS"
echo "logs:    $LOG_DIR"
echo ""

# run_benchmarks wrapper: bench <graph_path> <name> <log> <algos> <modes> <bidir> [extra flags...]
bench() {
    local gpath="$1" gname="$2" logf="$3" algos="$4" modes="$5" bidir="$6"; shift 6
    "$BENCH_BIN" \
        --input="$gpath" --format=bin --graph_type=timestamp \
        --graph_name="$gname" \
        --ts_start_seq="$STARTS_CSV" --ts_end_seq="$ENDS_CSV" \
        --window_labels="$LABELS_CSV" \
        --algos="$algos" --modes="$modes" \
        --rounds="$ROUNDS" --warmup_rounds="$WARMUP" \
        --bidirectional="$bidir" \
        --num_sources="$NUM_SOURCES" --top_sources="$TOP_SOURCES" \
        --source_seed="$SOURCE_SEED" \
        "$@" > "$logf" 2>&1
}

# pull_all <file> <pcre>  -> all matches, one per line
pull_all() { grep -oP "$2" "$1" 2>/dev/null || true; }

{
echo "=============================================================================="
echo " PASGAL bench summary  ($(date))"
echo " rounds=$ROUNDS warmup=$WARMUP threads=$NUM_THREADS sources=$NUM_SOURCES top=$TOP_SOURCES"
echo "=============================================================================="
} | tee "$SUMMARY"

for g in "${GRAPHS[@]}"; do
    gpath="$BIN_DIR/${g}.bin"
    if [[ ! -f "$gpath" ]]; then
        echo "[SKIP] $gpath not found" | tee -a "$SUMMARY"; continue
    fi

    ts_info=$("$TS_RANGE_BIN" "$gpath") || { echo "[FAIL] ts_range $g" | tee -a "$SUMMARY"; continue; }
    read -r n_vert n_edges min_ts max_ts < <(printf '%s\n' "$ts_info" | tail -n1)
    ts_span=$((max_ts - min_ts))

    labels=(); starts=(); ends=()
    for w in "${WINDOWS[@]}"; do
        IFS=',' read -r lo hi <<< "$w"
        if [[ "$ts_span" -eq 0 ]]; then s=$min_ts; e=$max_ts
        else s=$(( min_ts + ts_span * lo / 100 )); e=$(( min_ts + ts_span * hi / 100 )); fi
        labels+=("${lo}-${hi}pct"); starts+=("$s"); ends+=("$e")
    done
    STARTS_CSV=$(IFS=,; echo "${starts[*]}")
    ENDS_CSV=$(IFS=,; echo "${ends[*]}")
    LABELS_CSV=$(IFS=,; echo "${labels[*]}")

    echo ""
    echo "### $g  (n=$n_vert m=$n_edges ts=[$min_ts,$max_ts]) ###"

    lg_bd="$LOG_DIR/${g}_bfs_diropt.log"
    lg_bp="$LOG_DIR/${g}_bfs_pasgal.log"
    lg_sp="$LOG_DIR/${g}_scc_pasgal.log"
    lg_sb="$LOG_DIR/${g}_scc_batched.log"

    echo -n "  bfs diropt (temporal+static) ... "
    bench "$gpath" "$g" "$lg_bd" bfs temporal,static true --static_bfs_impl=diropt \
        && echo ok || echo "FAILED (see $lg_bd)"
    echo -n "  bfs pasgal (static) ... "
    bench "$gpath" "$g" "$lg_bp" bfs static true --static_bfs_impl=pasgal \
        && echo ok || echo "FAILED (see $lg_bp)"
    echo -n "  scc pasgal (temporal+static, bidirectional=false) ... "
    bench "$gpath" "$g" "$lg_sp" scc temporal,static false --scc_impl=pasgal \
        && echo ok || echo "FAILED (see $lg_sp)"
    echo -n "  scc batched (static, bidirectional=false) ... "
    bench "$gpath" "$g" "$lg_sb" scc static false --scc_impl=batched \
        && echo ok || echo "FAILED (see $lg_sb)"

    # ---- parse ----
    mapfile -t bfs_temporal < <(pull_all "$lg_bd" '^\[temporal_bfs\] avg_time_s=\K[0-9.eE+-]+')
    mapfile -t bfs_diropt   < <(pull_all "$lg_bd" '^\[static_bfs\] avg_time_s=\K[0-9.eE+-]+')
    mapfile -t bfs_pasgal   < <(pull_all "$lg_bp" '^\[static_bfs\] avg_time_s=\K[0-9.eE+-]+')
    sig_d=$(pull_all "$lg_bd" '^\[static_bfs\] source=\d+ round=\d+ reached=\d+' | md5sum | cut -d' ' -f1)
    sig_p=$(pull_all "$lg_bp" '^\[static_bfs\] source=\d+ round=\d+ reached=\d+' | md5sum | cut -d' ' -f1)
    n_reach_d=$(pull_all "$lg_bd" '^\[static_bfs\] source=\d+ round=\d+ reached=\d+' | wc -l)
    if [[ "$sig_d" == "$sig_p" && "$n_reach_d" -gt 0 ]]; then bfs_match="OK"; else bfs_match="MISMATCH"; fi

    mapfile -t scc_temporal < <(pull_all "$lg_sp" '^\[temporal_scc\] avg_time_s=\K[0-9.eE+-]+')
    mapfile -t scc_pasgal   < <(pull_all "$lg_sp" '^\[static_scc\] avg_time_s=\K[0-9.eE+-]+')
    mapfile -t scc_p_comp   < <(pull_all "$lg_sp" '^\[static_scc\] avg_time_s=[^ ]+ components=\K[0-9]+')
    mapfile -t scc_p_lg     < <(pull_all "$lg_sp" '^\[static_scc\] avg_time_s=[^ ]+ components=[0-9]+ largest_scc=\K[0-9]+')
    mapfile -t scc_batched  < <(pull_all "$lg_sb" '^\[static_scc\] avg_time_s=\K[0-9.eE+-]+')
    mapfile -t scc_b_comp   < <(pull_all "$lg_sb" '^\[static_scc\] avg_time_s=[^ ]+ components=\K[0-9]+')
    mapfile -t scc_b_lg     < <(pull_all "$lg_sb" '^\[static_scc\] avg_time_s=[^ ]+ components=[0-9]+ largest_scc=\K[0-9]+')

    {
    echo ""
    echo "--- $g  (n=$n_vert m=$n_edges) ---"
    printf "%-11s | %12s %13s %13s %8s %7s | %12s %13s %13s %11s %7s\n" \
        "window" "bfs_tmp_s" "bfs_diropt_s" "bfs_pasgal_s" "p/d" "reach" \
        "scc_tmp_s" "scc_pasgal_s" "scc_batch_s" "components" "comp"
    for ((i=0; i<${#labels[@]}; i++)); do
        bt=${bfs_temporal[$i]:-NA}; bd=${bfs_diropt[$i]:-NA}; bp=${bfs_pasgal[$i]:-NA}
        st=${scc_temporal[$i]:-NA}; sp=${scc_pasgal[$i]:-NA}; sb=${scc_batched[$i]:-NA}
        pc=${scc_p_comp[$i]:-NA};  bc=${scc_b_comp[$i]:-NA}
        pl=${scc_p_lg[$i]:-NA};    bl=${scc_b_lg[$i]:-NA}
        ratio=$(awk "BEGIN{ if (\"$bd\"+0 > 0 && \"$bp\" != \"NA\") printf \"%.2fx\", $bp/$bd; else print \"-\" }")
        if [[ "$pc" != "NA" && "$pc" == "$bc" && "$pl" == "$bl" ]]; then cm="OK"
        elif [[ "$pc" == "NA" || "$bc" == "NA" ]]; then cm="-"
        else cm="DIFF"; fi
        printf "%-11s | %12s %13s %13s %8s %7s | %12s %13s %13s %11s %7s\n" \
            "${labels[$i]}" "$bt" "$bd" "$bp" "$ratio" "$bfs_match" \
            "$st" "$sp" "$sb" "$pc/$bc" "$cm"
    done
    } | tee -a "$SUMMARY"
done

echo "" | tee -a "$SUMMARY"
echo "reach column: per-source reached sequences identical between diropt and pasgal (md5)." | tee -a "$SUMMARY"
echo "comp  column: static SCC components+largest identical between pasgal and batched."     | tee -a "$SUMMARY"
echo "Done. Full logs in $LOG_DIR ; summary in $SUMMARY"
