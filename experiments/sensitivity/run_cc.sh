#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="${ROOT_DIR:-$(realpath "$SCRIPT_DIR/../..")}"
DATASET_DIR="$(realpath "$DATASET_DIR")"
LOG_DIR="${SENS_LOG_DIR:-$SCRIPT_DIR/log/sensitivity_cc}"
CSV_FILE="${SENS_CSV:-$LOG_DIR/sensitivity.csv}"
BIN_CC="${BIN_CC:-$ROOT_DIR/build/benchmark/run_cc}"
BIN_INTERVAL="${BIN_INTERVAL:-$ROOT_DIR/build/benchmark/run}"
BIN_TSF="${BIN_TSF:-$ROOT_DIR/baselines/spannedCC/main}"
BIN_KAIROS="${BIN_KAIROS:-$ROOT_DIR/baselines/kairos/tgdb/build/apps/cc_cover}"
ROUNDS="${ROUNDS:-3}"
WARMUP="${WARMUP:-1}"
KAIROS_ROUNDS=3
NUM_QUERIES=20
FORCE="${FORCE:-0}"
MODELS="${MODELS:-timestamp,interval}"
# Set to 1 only if run_cc supports interval graphs and interval_container.
INTERVAL_CC_ONLY="${INTERVAL_CC_ONLY:-0}"
# Optional: reuse completed ParTG logs from the old sensitivity script.
OLD_LOG_DIR="${OLD_LOG_DIR:-}"
# Override suffix if the converted Kairos input files use a different name.
KAIROS_SUFFIX="${KAIROS_SUFFIX:-.txt.snap.ligra.symmetric}"
KAIROS_LIBS="$HOME/miniconda3/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
read -r -a DATASETS <<< "${SENS_DATASETS:-stackoverflow btc-stream}"
for dataset in "${DATASETS[@]}"; do
    case "$dataset" in
        stackoverflow|btc-stream) ;;
        *) echo "[Error] Unknown dataset: $dataset" >&2; exit 1 ;;
    esac
done
case "$MODELS" in
    timestamp|interval|timestamp,interval|interval,timestamp) ;;
    *) echo "[Error] Invalid MODELS=$MODELS" >&2; exit 1 ;;
esac
RATIOS=(0.8 0.4 0.2 0.1)

require_file() { [[ -s "$1" ]] || { echo "[Error] Missing or empty: $1" >&2; exit 1; }; }
require_bin() { [[ -x "$1" ]] || { echo "[Error] Executable not found: $1" >&2; exit 1; }; }

# Cache a command only after exit success and successful timing parsing.
# Refuse reuse when its command or input metadata changes.
run_logged() {
    local log="$1" key="$2"; shift 2
    local tmp="${log}.tmp.$$" rc
    mkdir -p "$(dirname "$log")"
    if [[ "$FORCE" != 1 && -s "$log" && -f "$log.ok" && -f "$log.key" ]] &&
       [[ "$(cat "$log.key")" == "$key" ]]; then
        echo "[Skip] $log" >&2
        return 0
    fi
    rm -f "$log.ok"
    echo "[Run] $log" >&2
    if "$@" > "$tmp" 2>&1; then
        mv -f "$tmp" "$log"
        printf '%s\n' "$key" > "$log.key"
    else
        rc=$?
        mv -f "$tmp" "$log"
        echo "[Error] exit=$rc; see $log" >&2
        return "$rc"
    fi
}

# Use file metadata for large graph/binary inputs; hash small query files.
cache_key() {
    local query="$1"; shift
    printf 'rounds=%s warmup=%s kairos_rounds=%s\n' "$ROUNDS" "$WARMUP" "$KAIROS_ROUNDS"
    printf 'PARLAY_NUM_THREADS=%s OMP_NUM_THREADS=%s CILK_NWORKERS=%s\n' \
        "${PARLAY_NUM_THREADS:-}" "${OMP_NUM_THREADS:-}" "${CILK_NWORKERS:-}"
    sha256sum "$query"
    local f
    for f in "$@"; do stat -Lc '%n %s %y %i' "$f"; done
}

parse_partg() {
    awk -v expected="$NUM_QUERIES" '
        /^\[temporal_cc\] avg_time_s=/ {
            v=$2; sub(/^avg_time_s=/,"",v)
            if (v !~ /^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$/) bad=1
            sum+=v; n++
        }
        END {
            if (bad || n!=expected) {
                printf "[Error] %s: expected %d valid CC times, got %d\n", FILENAME, expected, n > "/dev/stderr"; exit 1
            }
            printf "%.9f\n", sum
        }' "$1"
}

parse_tsf() {
    # Query completed in 178095872μs (2min 58s) -> 178.095872 s.
    awk '
        /^Query completed in / {
            if ($4 !~ /^[0-9]+(μs|µs|us)$/) bad=1
            sum=$4+0; n++
        }
        END {
            if (bad || n!=1) {
                printf "[Error] %s: expected one valid TSF query total, got %d\n", FILENAME, n > "/dev/stderr"; exit 1
            }
            printf "%.9f\n", sum/1000000
        }' "$1"
}

parse_kairos() {
    awk -v expected="$KAIROS_ROUNDS" '
        /^runtime[[:space:]]*:[[:space:]]*PBBS-time:/ {
            if ($NF !~ /^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$/) bad=1
            sum+=$NF; n++
        }
        END {
            if (bad || n!=expected) {
                printf "[Error] %s: expected %d valid PBBS runtimes, got %d\n", FILENAME, expected, n > "/dev/stderr"; exit 1
            }
            printf "%.9f\n", sum/n
        }' "$1"
}

append_csv() {
    local dataset="$1" model="$2" ratio="$3" method="$4" seconds="$5"
    printf '%s,%s,%s,CC,%s,%s\n' "$dataset" "$model" "$ratio" "$method" "$seconds" >> "$CSV_FILE"
    echo "[Result] $dataset $model ratio=$ratio $method = $seconds s"
}

# Read exactly 20 integer point queries, accepting blank lines and comments.
read_points() {
    awk -v expected="$NUM_QUERIES" '
        { sub(/\r$/, ""); gsub(/^[[:space:]]+|[[:space:]]+$/, "") }
        /^$/ || /^#/ { next }
        !/^-?[0-9]+$/ { bad=1; next }
        { print; n++ }
        END { if (bad || n!=expected) { printf "[Error] %s: expected %d integer timestamps, got %d\n", FILENAME,expected,n > "/dev/stderr"; exit 1 } }
    ' "$1"
}

reuse_old_partg() {
    local old="$1"
    [[ "$FORCE" != 1 && -n "$OLD_LOG_DIR" && -s "$old" && -f "$old.ok" ]] || return 1
    parse_partg "$old"
}

if [[ ",$MODELS," == *,timestamp,* ]]; then
    require_bin "$BIN_CC"; require_bin "$BIN_TSF"
fi
if [[ ",$MODELS," == *,interval,* ]]; then
    if [[ "$INTERVAL_CC_ONLY" == 1 ]]; then require_bin "$BIN_CC"; else require_bin "$BIN_INTERVAL"; fi
    require_bin "$BIN_KAIROS"
fi
mkdir -p "$LOG_DIR" "$(dirname "$CSV_FILE")"
printf 'dataset,model,ratio,application,method,total_time_s\n' > "$CSV_FILE"

for dataset in "${DATASETS[@]}"; do
    dir="$DATASET_DIR/$dataset"
    for ratio in "${RATIOS[@]}"; do
        if [[ ",$MODELS," == *,timestamp,* ]]; then
            graph_bin="$dir/timestamp.bin"
            graph_txt="$dir/timestamp.txt"
            query="$dir/timestamp_query${ratio}.txt"
            for f in "$graph_bin" "$graph_txt" "$query"; do require_file "$f"; done
            base="$LOG_DIR/$dataset/timestamp/$ratio"
            mkdir -p "$base"

            log="$base/csr.log"
            if seconds=$(reuse_old_partg "$OLD_LOG_DIR/$dataset/timestamp/$ratio/cc.log"); then
                echo "[Reuse old] $dataset timestamp $ratio CSR" >&2
            else
                key=$(cache_key "$query" "$graph_bin" "$BIN_CC")
                run_logged "$log" "$key" "$BIN_CC" \
                    --graph_type=timestamp --graph_name="$dataset" \
                    --input="$graph_bin" --format=bin --query_file="$query" \
                    --rounds="$ROUNDS" --warmup_rounds="$WARMUP" \
                    --bidirectional=true --modes=temporal
                seconds=$(parse_partg "$log"); touch "$log.ok"
            fi
            append_csv "$dataset" timestamp "$ratio" CSR "$seconds"

            log="$base/tsf.log"
            key=$(cache_key "$query" "$graph_txt" "$BIN_TSF")
            run_logged "$log" "$key" "$BIN_TSF" "$graph_txt" "$query" /dev/null TSF-MSF
            seconds=$(parse_tsf "$log"); touch "$log.ok"
            append_csv "$dataset" timestamp "$ratio" TSF "$seconds"
        fi

        if [[ ",$MODELS," == *,interval,* ]]; then
            graph_bin="$dir/interval${ratio}.bin"
            kairos_graph="$dir/interval${ratio}${KAIROS_SUFFIX}"
            query="$dir/interval_query.txt"
            for f in "$graph_bin" "$kairos_graph" "$query"; do require_file "$f"; done
            points=$(read_points "$query")
            queries=$(printf '%s\n' "$points" | paste -sd, -)
            base="$LOG_DIR/$dataset/interval/$ratio"
            mkdir -p "$base"

            log="$base/it.log"
            if seconds=$(reuse_old_partg "$OLD_LOG_DIR/$dataset/interval/$ratio/algorithms.log"); then
                echo "[Reuse old] $dataset interval $ratio IT" >&2
            else
                if [[ "$INTERVAL_CC_ONLY" == 1 ]]; then
                    key=$(cache_key "$query" "$graph_bin" "$BIN_CC"); key+=$'\ncc_only=1'
                    run_logged "$log" "$key" "$BIN_CC" \
                        --graph_type=interval --graph_name="$dataset" \
                        --input="$graph_bin" --format=bin --query_file="$query" \
                        --rounds="$ROUNDS" --warmup_rounds="$WARMUP" \
                        --bidirectional=true --modes=temporal --interval_container=interval_tree
                else
                    # This is the verified invocation from the old script. It may
                    # also execute BFS and k-core; only CC timings are collected.
                    sources="$dir/sources.txt"; require_file "$sources"
                    key=$(cache_key "$query" "$graph_bin" "$BIN_INTERVAL" "$sources"); key+=$'\ncc_only=0'
                    run_logged "$log" "$key" "$BIN_INTERVAL" \
                        --graph_type=interval --graph_name="$dataset" \
                        --input="$graph_bin" --format=bin \
                        --ts_start_seq="$queries" --ts_end_seq="$queries" \
                        --sources_file="$sources" --num_sources=10 \
                        --rounds="$ROUNDS" --warmup_rounds="$WARMUP" \
                        --bidirectional=true --interval_container=interval_tree
                fi
                seconds=$(parse_partg "$log"); touch "$log.ok"
            fi
            append_csv "$dataset" interval "$ratio" IT "$seconds"

            # One log and completion marker per point query: resume at any query.
            key_base=$(cache_key "$query" "$kairos_graph" "$BIN_KAIROS")
            key_base+=$'\n'"LD_LIBRARY_PATH=$KAIROS_LIBS"
            qidx=0
            total=0
            while IFS= read -r ts; do
                qidx=$((qidx+1))
                printf -v qname 'query_%02d' "$qidx"
                log="$base/kairos/$qname.log"
                key="$key_base"$'\n'"timestamp=$ts"
                run_logged "$log" "$key" env LD_LIBRARY_PATH="$KAIROS_LIBS" \
                    "$BIN_KAIROS" "$kairos_graph" "$ts" "$ts"
                avg=$(parse_kairos "$log"); touch "$log.ok"
                total=$(awk -v a="$total" -v b="$avg" 'BEGIN { printf "%.9f", a+b }')
            done <<< "$points"
            append_csv "$dataset" interval "$ratio" Kairos "$total"
        fi
    done
done

echo "[Done] CSV: $CSV_FILE"
echo "[Done] Data rows: $(( $(wc -l < "$CSV_FILE") - 1 ))"
