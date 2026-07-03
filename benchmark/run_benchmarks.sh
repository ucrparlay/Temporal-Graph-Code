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
cmake --build . -j"$(nproc)" --target ts_range run_benchmarks
echo "=== Build complete ==="
echo ""

# ---- Build the KTFC (k,t,f)-core external baseline (plain g++, no cmake) ----
# Disabled by default (slow serial baseline); enable with RUN_KTFC=1.
if [[ "${RUN_KTFC:-0}" == "1" ]]; then
    echo "=== Building KTFC baseline ==="
    if make -C "$PROJECT_DIR/baselines/kcore/KTFC/code" query-baseline; then
        echo "=== KTFC build complete ==="
    else
        echo "WARNING: KTFC build failed; ktfc rows will be skipped"
    fi
    echo ""
fi

# ---- Configuration ----
TIMESTAMP_BIN_DIR=/data/xding9001/GraphTide/signal_graphs
INTERVAL_BIN_DIR=/data/xding9001/GraphTide/update_graphs

# Explicit graph lists (basename only, with .bin suffix). Leave empty to
# auto-discover every *.bin under the corresponding directory.
# To skip a problematic graph: comment it out here, or set SKIP_GRAPHS below.
TIMESTAMP_GRAPHS=(
    # bluesky.bin                   # done in run 20260630_183146
    btc_stream_unweighted.bin
    # coa.bin                       # FAILED on every window in last run
    copresence-Thiers13.bin
    ethereum.bin                    # very slow on kcore_hb (~2000s/round on wide windows)
    flight_opensky.bin
    ia-online-ads-criteo.bin
    ia-online-ads-criteo-attrs.bin
    linux.bin
    llvm.bin
    nyc_yellow_taxi.bin
    org.bin
    pub.bin
    rec-amazon-ratings.bin
    rec-amz-Books.bin
    rec-amz-CDs-and-Vinyl.bin
    rec-amz-Cell-Phones-and-Acc.bin
    rec-amz-Clothing-Shoes-Jewelry.bin
    rec-amz-Electronics.bin
    rec-amz-Home-and-Kitchen.bin
    rec-amz-Movies-and-TV.bin
    rec-amz-Sports-and-Outdoors.bin
    # reddit.bin                    # FAILED (load_s≈75s, 8.9B edges — likely OOM)
    ref.bin
    # semantic_scholar_sorted.bin   # FAILED on every window in last run
    soc-bitcoin.bin
    soc-flickr-growth.bin
    soc-youtube-growth.bin
    sx-stackoverflow.bin
    ven.bin
)
INTERVAL_GRAPHS=(
    africa.bin
    asia.bin
    australia-oceania.bin
    central-america.bin
    europe.bin
    north-america.bin
    planet.bin
    south-america.bin
    wikipedia.bin
)

# Fallback: if a list above is empty, auto-discover *.bin in the directory.
shopt -s nullglob
if [[ ${#TIMESTAMP_GRAPHS[@]} -eq 0 ]]; then
    TIMESTAMP_GRAPHS=("$TIMESTAMP_BIN_DIR"/*.bin)
    TIMESTAMP_GRAPHS=("${TIMESTAMP_GRAPHS[@]##*/}")
fi
if [[ ${#INTERVAL_GRAPHS[@]} -eq 0 ]]; then
    INTERVAL_GRAPHS=("$INTERVAL_BIN_DIR"/*.bin)
    INTERVAL_GRAPHS=("${INTERVAL_GRAPHS[@]##*/}")
fi
shopt -u nullglob

BUILD_DIR="$PROJECT_DIR/build/benchmark"
BENCH_BIN="$BUILD_DIR/run_benchmarks"
TS_RANGE_BIN="$BUILD_DIR/ts_range"

# Algorithms and modes to run per graph (run_benchmarks dispatches every
# (algo × mode × window) cross product against a single in-memory graph).
# tcd/otcd are temporal-only and timestamp-graph-only; the cpp dispatcher
# emits [bench_section_skip] for unsupported combinations.
# Override with RUN_ALGOS=bfs (comma-separated, e.g. RUN_ALGOS=bfs,kcore_k)
# to run a one-off algo set without editing the list below.
if [[ -n "${RUN_ALGOS:-}" ]]; then
    IFS=',' read -r -a ALGOS <<< "$RUN_ALGOS"
else
    ALGOS=(
        # bfs
        # kcore_hb
        kcore_k
        # tcd
        otcd
        # scc                         # PASGAL SCC port; needs --bidirectional=false to be meaningful
    )
fi
MODES=(temporal static)

# Timestamp graphs: range queries [ts_start, ts_end].
# Each entry is "lo_pct,hi_pct" (of the [min_ts, max_ts] range).
WINDOWS=(
    "0,25"      # first quarter
    # "25,50"     # second quarter
    # "50,75"     # third quarter
    "75,100"    # fourth quarter
    # "0,50"      # first half
    "50,100"    # second half
    # "0,100"     # full range
)

# Interval graphs: single-timestamp queries (snapshot at t).
# ts_start == ts_end triggers IvPred::Cover(t) in MakeIntervalPredicates.
INTERVAL_QUERY_PCTS=(10 30 50 70 90)

ROUNDS=${ROUNDS:-3}
WARMUP=${WARMUP:-1}
# Comma-separated list of graph base names to skip entirely (matches "graph_name"
# without the .bin suffix). Example: SKIP_GRAPHS=stackoverflow,wiki-talk
SKIP_GRAPHS=${SKIP_GRAPHS:-""}
# Comma-separated list of algorithm names to skip (matches ALGOS).
# Example: SKIP_ALGOS=kcore_hb
SKIP_ALGOS=${SKIP_ALGOS:-""}
# Which dataset groups to run: "timestamp", "interval", or "timestamp,interval".
# Example: RUN_GROUPS=timestamp skips the interval (OSM) graphs entirely.
RUN_GROUPS=${RUN_GROUPS:-"timestamp,interval"}
# BFS multi-source config (static & temporal pick the SAME sources from this seed)
BFS_NUM_SOURCES=${BFS_NUM_SOURCES:-7}
BFS_TOP_SOURCES=${BFS_TOP_SOURCES:-5}
BFS_SOURCE_SEED=${BFS_SOURCE_SEED:-42}
# Static BFS engine: 'diropt' (direction-optimizing), 'pasgal' (full PASGAL
# port: hashbags + sampled frontier estimation + local queues), or 'simple'.
STATIC_BFS_IMPL=${STATIC_BFS_IMPL:-diropt}
# SCC engine (both modes): 'pasgal' (PASGAL port: trim + pivot reach +
# batched multi-reach) or 'batched' (in-house batched reachability).
SCC_IMPL=${SCC_IMPL:-pasgal}
# TCD/OTCD config
TCD_K=${TCD_K:-10}
# kcore_k implementation: 'auto' enables the hub-sampling peel only when the
# window has a vertex with degree >= k + KCORE_K_SAMPLE_SLACK; 'sampled' /
# 'simple' force one engine.
KCORE_K_IMPL=${KCORE_K_IMPL:-auto}
KCORE_K_SAMPLE_SLACK=${KCORE_K_SAMPLE_SLACK:-20000}
# KTFC (k,t,f)-core baseline config (external serial binary, see
# baselines/kcore/KTFC). Runs per window with k=KTFC_K, t=KTFC_T, f=KTFC_F;
# the default (t=1, f=0.5) degenerates to the plain k-core so its core size
# is directly comparable to kcore_k. Skip with SKIP_ALGOS=ktfc.
# Only timestamp graphs within its fixed limits (VMAX=4e6 vertices,
# EMAX=7e7 updates) are run.
# KTFC is the slow external serial baseline; OFF by default. Set RUN_KTFC=1 to
# build and run it.
RUN_KTFC=${RUN_KTFC:-0}
KTFC_K=${KTFC_K:-10}
KTFC_T=${KTFC_T:-1}
KTFC_F=${KTFC_F:-0.5}
KTFC_ROUNDS=${KTFC_ROUNDS:-$ROUNDS}
KTFC_BIN="$PROJECT_DIR/baselines/kcore/KTFC/code/query-baseline"
NUM_THREADS=${NUM_THREADS:-224}
LOG_DIR=${LOG_DIR:-"$SCRIPT_DIR/results"}
RUN_TAG=${RUN_TAG:-"$(date +%Y%m%d_%H%M%S)"}
CSV_FILE=${CSV_FILE:-"${LOG_DIR}/benchmark_results_${RUN_TAG}.csv"}
SECTIONS_DIR="${LOG_DIR}/sections_${RUN_TAG}"

mkdir -p "$LOG_DIR" "$SECTIONS_DIR"

export OMP_NUM_THREADS=$NUM_THREADS
export PARLAY_NUM_THREADS=$NUM_THREADS

# CSV header — same schema as before so csv_pivot.py still works.
# Per-phase load/extract columns are kept as placeholders (bench_common.h
# does not currently emit `[load_phase]` / `[extract_phase]` markers; the
# columns stay empty unless those prints are added later).
# Only write the header when starting a fresh file; if CSV_FILE already exists
# (e.g. resuming a run into the same file), append new rows instead of clobbering.
if [[ ! -f "$CSV_FILE" ]]; then
    echo "graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,extract_s,load_s,read_raw_s,build_edges_s,build_csr_s,sort_s,convert_s,build_tree_s,filter_s,offsets_s,flatten_s,num_vertices,num_edges,window_edges,extra_info,unique_directed_edges,duplicate_edges" > "$CSV_FILE"
fi

echo "=== Temporal Graph Algorithm Benchmarks ==="
echo "threads=$NUM_THREADS  rounds=$ROUNDS  warmup=$WARMUP"
echo "bfs: num_sources=$BFS_NUM_SOURCES top=$BFS_TOP_SOURCES seed=$BFS_SOURCE_SEED static_impl=$STATIC_BFS_IMPL"
echo "tcd: k=$TCD_K"
echo "windows: ${WINDOWS[*]}"
echo "log_dir=$LOG_DIR  csv=$CSV_FILE  sections=$SECTIONS_DIR"
echo "timestamp graphs (${#TIMESTAMP_GRAPHS[@]}): ${TIMESTAMP_GRAPHS[*]:-<none>}"
echo "interval  graphs (${#INTERVAL_GRAPHS[@]}): ${INTERVAL_GRAPHS[*]:-<none>}"
[[ -n "$SKIP_GRAPHS" ]] && echo "skip graphs: $SKIP_GRAPHS"
[[ -n "$SKIP_ALGOS"  ]] && echo "skip algos:  $SKIP_ALGOS"
echo ""

# Helper: returns 0 if $1 is in the comma-separated list $2.
in_csv_list() {
    local needle="$1" list="$2"
    [[ -z "$list" ]] && return 1
    [[ ",$list," == *",$needle,"* ]]
}

if [[ ! -x "$TS_RANGE_BIN" ]]; then
    echo "ERROR: ts_range binary not found at $TS_RANGE_BIN"
    exit 1
fi
if [[ ! -x "$BENCH_BIN" ]]; then
    echo "ERROR: run_benchmarks binary not found at $BENCH_BIN"
    exit 1
fi

# Join an array with a delimiter. Usage: join_by , "${arr[@]}"
join_by() {
    local IFS="$1"; shift; echo "$*"
}

# Pull a metric out of a per-section log file. $1=section file, $2=regex,
# $3=which match (head|tail).
pull() {
    local file="$1" pat="$2" pick="${3:-tail}"
    if [[ ! -f "$file" ]]; then echo ""; return; fi
    grep -oP "$pat" "$file" | "${pick}" -1 || true
}

# Emit one CSV row from a parsed section file.
emit_section_row() {
    local sec="$1" graph_name="$2" graph_type="$3" \
          algo="$4" mode="$5" window_label="$6" ts_start="$7" ts_end="$8" \
          n_vert="$9" n_edges="${10}" load_s="${11}"

    local avg_time extract_s window_edges window_unique_dir window_dup extra
    avg_time=$(pull "$sec" 'avg_time_s=\K[0-9.eE+-]+' tail)
    [[ -z "$avg_time" ]] && avg_time="N/A"
    extract_s=$(pull "$sec" 'extract_s=\K[0-9.eE+-]+' tail)
    # Per-window edge stats; only emitted by static sections (where
    # ExtractStaticGraph runs and EmitQueryInfo prints them). For
    # temporal sections these stay empty and csv_pivot.py copies them
    # from the matching static row.
    window_edges=$(pull "$sec" 'window_edges=\K[0-9]+' head)
    window_unique_dir=$(pull "$sec" 'window_unique_directed=\K[0-9]+' head)
    window_dup=$(pull "$sec" 'window_duplicate=\K[0-9]+' head)

    extra=""
    case "$algo" in
        bfs)      extra=$(pull "$sec" 'reached=\K[0-9]+' tail) ;;
        pagerank) extra=$(pull "$sec" 'converged_iters=\K[0-9]+' tail) ;;
        cc)       extra=$(pull "$sec" 'components=\K[0-9]+' tail) ;;
        scc)      extra=$(pull "$sec" 'components=\K[0-9]+' tail) ;;
        kcore_hb) extra=$(pull "$sec" 'largest_core=\K[0-9]+' tail) ;;
        kcore_k)  extra=$(pull "$sec" 'largest_core=\K[0-9]+' tail) ;;
        tcd|otcd) extra=$(pull "$sec" 'largest_core=\K[0-9]+' tail) ;;
    esac

    echo "$graph_name,$algo,$mode,$window_label,$ts_start,$ts_end,$avg_time,$extract_s,$load_s,,,,,,,,,,$n_vert,$n_edges,$window_edges,$extra,$window_unique_dir,$window_dup" >> "$CSV_FILE"
}

# Emit a FAILED-row placeholder when no section file exists for a config.
emit_failed_row() {
    local graph_name="$1" algo="$2" mode="$3" window_label="$4" \
          ts_start="$5" ts_end="$6" n_vert="$7" n_edges="$8" load_s="$9"
    echo "$graph_name,$algo,$mode,$window_label,$ts_start,$ts_end,FAILED,,$load_s,,,,,,,,,,$n_vert,$n_edges,,,," >> "$CSV_FILE"
}

run_one_graph() {
    local base_dir="$1" graph_type="$2" needs_sudo="$3" graph="$4"
    local graph_path="${base_dir}/${graph}"
    local graph_name="${graph%.bin}"

    if in_csv_list "$graph_name" "$SKIP_GRAPHS"; then
        echo "[SKIP graph] $graph_name (in SKIP_GRAPHS)"
        return
    fi

    if [[ "$needs_sudo" == "true" ]]; then
        if ! sudo test -f "$graph_path"; then
            echo "[SKIP] $graph_path not found"; return
        fi
    elif [[ ! -f "$graph_path" ]]; then
        echo "[SKIP] $graph_path not found"; return
    fi

    echo "=========================================="
    echo "Graph: $graph_name ($graph_type)"
    echo "=========================================="

    local ts_info n_vert n_edges min_ts max_ts ts_span
    if [[ "$needs_sudo" == "true" ]]; then
        ts_info=$(sudo "$TS_RANGE_BIN" "$graph_path")
    else
        ts_info=$("$TS_RANGE_BIN" "$graph_path")
    fi
    read -r n_vert n_edges min_ts max_ts < <(printf '%s\n' "$ts_info" | tail -n1)
    ts_span=$((max_ts - min_ts))
    echo "  n=$n_vert  edges=$n_edges  ts_range=[$min_ts, $max_ts]  span=$ts_span"
    echo "  graph_type=$graph_type  input=$graph_path"

    # Build per-graph window list.
    local labels=() starts=() ends=()
    if [[ "$graph_type" == "interval" ]]; then
        for pct in "${INTERVAL_QUERY_PCTS[@]}"; do
            local q
            if [[ "$ts_span" -eq 0 ]]; then q=$min_ts
            else q=$(( min_ts + ts_span * pct / 100 )); fi
            labels+=("${pct}pct"); starts+=("$q"); ends+=("$q")
        done
    else
        for window in "${WINDOWS[@]}"; do
            IFS=',' read -r lo_pct hi_pct <<< "$window"
            local s e
            if [[ "$ts_span" -eq 0 ]]; then s=$min_ts; e=$max_ts
            else
                s=$(( min_ts + ts_span * lo_pct / 100 ))
                e=$(( min_ts + ts_span * hi_pct / 100 ))
            fi
            labels+=("${lo_pct}-${hi_pct}pct"); starts+=("$s"); ends+=("$e")
        done
    fi

    # Filter SKIP_ALGOS out of the algos list.
    local effective_algos=()
    local a
    for a in "${ALGOS[@]}"; do
        if in_csv_list "$a" "$SKIP_ALGOS"; then
            echo "[SKIP algo] $a (in SKIP_ALGOS)"
        else
            effective_algos+=("$a")
        fi
    done
    if [[ ${#effective_algos[@]} -eq 0 ]]; then
        echo "[SKIP graph] $graph_name: all algos filtered"
        return
    fi

    local algos_csv modes_csv labels_csv starts_csv ends_csv
    algos_csv=$(join_by , "${effective_algos[@]}")
    modes_csv=$(join_by , "${MODES[@]}")
    labels_csv=$(join_by , "${labels[@]}")
    starts_csv=$(join_by , "${starts[@]}")
    ends_csv=$(join_by , "${ends[@]}")

    local combined_log="$LOG_DIR/${graph_name}_combined.log"
    local sec_dir="$SECTIONS_DIR/$graph_name"
    rm -rf "$sec_dir"; mkdir -p "$sec_dir"

    echo "  windows: $labels_csv"
    echo "  algos:   $algos_csv"
    echo "  modes:   $modes_csv"
    echo -n "  running run_benchmarks ... "

    local cmd=(
        "$BENCH_BIN"
        --input="$graph_path"
        --format=bin
        --graph_type="$graph_type"
        --graph_name="$graph_name"
        --ts_start_seq="$starts_csv"
        --ts_end_seq="$ends_csv"
        --window_labels="$labels_csv"
        --algos="$algos_csv"
        --modes="$modes_csv"
        --rounds="$ROUNDS"
        --warmup_rounds="$WARMUP"
        --bidirectional=true
        --num_sources="$BFS_NUM_SOURCES"
        --top_sources="$BFS_TOP_SOURCES"
        --source_seed="$BFS_SOURCE_SEED"
        --static_bfs_impl="$STATIC_BFS_IMPL"
        --scc_impl="$SCC_IMPL"
        --tcd_k="$TCD_K"
        --kcore_k_impl="$KCORE_K_IMPL"
        --kcore_k_sample_slack="$KCORE_K_SAMPLE_SLACK"
    )
    if [[ "$needs_sudo" == "true" ]]; then cmd=(sudo "${cmd[@]}"); fi

    local rc=0
    "${cmd[@]}" > "$combined_log" 2>&1 || rc=$?
    if [[ $rc -eq 0 ]]; then
        echo "ok"
    else
        echo "FAILED (rc=$rc, see $combined_log)"
    fi

    # Pull the per-graph load_s from [graph_info].
    local load_s
    load_s=$(grep -oP '\[graph_info\][^\n]* load_s=\K[0-9.eE+-]+' "$combined_log" | tail -1 || true)

    # Split combined log into per-section files.
    awk -v outdir="$sec_dir" '
        BEGIN { fname=""; n=0 }
        /^\[bench_section_begin\]/ {
            n++
            fname = outdir "/section_" sprintf("%04d", n) ".log"
            print > fname
            next
        }
        /^\[bench_section_end\]/ {
            if (fname != "") {
                print > fname
                close(fname)
            }
            fname=""
            next
        }
        fname != "" { print > fname }
    ' "$combined_log"

    # Index section files by (algo, mode, window_label) so we can detect
    # which configs actually completed.
    declare -A sec_by_key
    sec_by_key=()
    local sec
    for sec in "$sec_dir"/section_*.log; do
        [[ -f "$sec" ]] || continue
        local hdr s_algo s_mode s_wl
        hdr=$(grep -m1 '^\[bench_section_begin\]' "$sec" || true)
        [[ -z "$hdr" ]] && continue
        s_algo=$(echo "$hdr" | grep -oP 'algo=\K[^ ]+' || echo "")
        s_mode=$(echo "$hdr" | grep -oP 'mode=\K[^ ]+' || echo "")
        s_wl=$(echo "$hdr"   | grep -oP 'window_label=\K[^ ]+' || echo "")
        if [[ -n "$s_algo" && -n "$s_mode" && -n "$s_wl" ]]; then
            sec_by_key["${s_algo}|${s_mode}|${s_wl}"]="$sec"
        fi
    done

    # Emit one CSV row per (algo, mode, window) in the order the cpp
    # ran them so the resulting CSV order is stable.
    local i m
    for ((i=0; i<${#labels[@]}; i++)); do
        local wl="${labels[$i]}" s="${starts[$i]}" e="${ends[$i]}"
        for a in "${effective_algos[@]}"; do
            for m in "${MODES[@]}"; do
                local key="${a}|${m}|${wl}"
                local sec_file="${sec_by_key[$key]:-}"
                if [[ -n "$sec_file" ]]; then
                    emit_section_row "$sec_file" "$graph_name" "$graph_type" \
                        "$a" "$m" "$wl" "$s" "$e" "$n_vert" "$n_edges" "$load_s"
                else
                    emit_failed_row "$graph_name" "$a" "$m" "$wl" \
                        "$s" "$e" "$n_vert" "$n_edges" "$load_s"
                fi
            done
        done
    done

    # ---- KTFC (k,t,f)-core external baseline (serial, own loader) ----
    # One process per (window, round); its printed time (microseconds) covers
    # the query phase: multi-edge dedup + adjacency build + core decomposition
    # + t-frequency checks. File read / window filter / id remap are excluded,
    # mirroring kcore_k whose timed loop also dedups the window's multi-edges
    # while graph load + window extraction stay outside avg_time_s.
    if [[ "$RUN_KTFC" == "1" ]] && [[ "$graph_type" == "timestamp" ]] && ! in_csv_list "ktfc" "$SKIP_ALGOS"; then
        if [[ ! -x "$KTFC_BIN" ]]; then
            echo "[SKIP ktfc] $KTFC_BIN not built"
        elif (( n_vert >= 4000000 )) || (( n_edges >= 70000000 )); then
            echo "[SKIP ktfc] $graph_name exceeds KTFC limits (n=$n_vert, updates=$n_edges)"
        else
            local ki kr
            for ((ki=0; ki<${#labels[@]}; ki++)); do
                local wl="${labels[$ki]}" s="${starts[$ki]}" e="${ends[$ki]}"
                local total_us=0 nruns=0 core_sz="" kt_load=""
                echo -n "  ktfc k=$KTFC_K t=$KTFC_T f=$KTFC_F window=$wl ... "
                for ((kr=0; kr<KTFC_ROUNDS; kr++)); do
                    local kt_log="$sec_dir/ktfc_${wl}_r${kr}.log"
                    local t0 t1 us
                    t0=$(date +%s.%N)
                    "$KTFC_BIN" "$graph_path" "$KTFC_K" "$KTFC_T" "$KTFC_F" 0 \
                        "$s" "$e" > "$kt_log" 2>&1 || true
                    t1=$(date +%s.%N)
                    us=$(grep -oP '^[0-9]+\.[0-9]+' "$kt_log" | head -1 || true)
                    if [[ -n "$us" ]]; then
                        total_us=$(awk "BEGIN{print $total_us + $us}")
                        nruns=$((nruns + 1))
                        kt_load=$(awk "BEGIN{print ($t1 - $t0) - $us/1000000}")
                    fi
                    core_sz=$(grep -oP 'ktf_core_size=\K[0-9]+' "$kt_log" | tail -1 || true)
                done
                if (( nruns > 0 )); then
                    local kt_avg
                    kt_avg=$(awk "BEGIN{print ($total_us / $nruns) / 1000000}")
                    echo "avg_time_s=$kt_avg core_size=$core_sz"
                    echo "$graph_name,ktfc,baseline,$wl,$s,$e,$kt_avg,,$kt_load,,,,,,,,,,$n_vert,$n_edges,,$core_sz,," >> "$CSV_FILE"
                else
                    echo "FAILED (see $sec_dir/ktfc_${wl}_r*.log)"
                    echo "$graph_name,ktfc,baseline,$wl,$s,$e,FAILED,,,,,,,,,,,,$n_vert,$n_edges,,,," >> "$CSV_FILE"
                fi
            done
        fi
    fi
    echo ""
}

run_dataset_group() {
    local base_dir="$1" graph_type="$2" needs_sudo="$3"; shift 3
    local graphs=("$@")
    local g
    for g in "${graphs[@]}"; do
        run_one_graph "$base_dir" "$graph_type" "$needs_sudo" "$g"
    done
}

if in_csv_list "timestamp" "$RUN_GROUPS"; then
    run_dataset_group "$TIMESTAMP_BIN_DIR" "timestamp" "false" "${TIMESTAMP_GRAPHS[@]}"
fi
if in_csv_list "interval" "$RUN_GROUPS"; then
    run_dataset_group "$INTERVAL_BIN_DIR"  "interval"  "false" "${INTERVAL_GRAPHS[@]}"
fi

echo "=== Done. Results in $CSV_FILE ==="

# Pivot the long-form CSV into wide-form summary + breakdown CSVs.
PIVOT_SCRIPT="${SCRIPT_DIR}/csv_pivot.py"
if [[ -f "$PIVOT_SCRIPT" ]]; then
    python3 "$PIVOT_SCRIPT" "$CSV_FILE" || \
        echo "WARNING: csv_pivot.py failed; long-form CSV is still at $CSV_FILE"
fi
