#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATASET_DIR="$(realpath "$DATASET_DIR")"
BIN="${BIN:-$SCRIPT_DIR/../../build/benchmark/run_kcore_query}"
LOG_DIR="${LOG_DIR:-$SCRIPT_DIR/log/timestamp_ours_kcoreq}"

# Benchmark settings. Override via environment variables if needed.
MODES="${MODES:-temporal}"                  # temporal | static | temporal,static
ROUNDS="${ROUNDS:-3}"
WARMUP_ROUNDS="${WARMUP_ROUNDS:-1}"
KCORE_IMPL="${KCORE_IMPL:-auto}"             # auto | sampled | simple
KCORE_SAMPLE_SLACK="${KCORE_SAMPLE_SLACK:-4096}"
BIDIRECTIONAL="${BIDIRECTIONAL:-true}"      # historical k-core uses an undirected graph

# Run all by default; specify dataset directory names as positional arguments
# to run only selected ones, e.g. ./timestamp_ours_kcoreq.sh growth bitcoin.
if (( $# > 0 )); then
    DATASETS=("$@")
else
    DATASETS=(
        growth youtube stackoverflow 
    reddit 
    btc-stream bitcoin wikipedia reference
    )
fi

mkdir -p "$LOG_DIR"

if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    echo "        Build run_kcoreq or set BIN=/absolute/path/to/executable" >&2
    exit 1
fi
BIN="$(realpath "$BIN")"

# Folder names and names appearing in benchmark logs need not be identical.
get_graph_name() {
    case "$1" in
        growth) echo "flickr-growth" ;;
        reddit) echo "reddit-reply" ;;
        *) echo "$1" ;;
    esac
}

# timestamp_kcoreq.cpp ALREADY reports the sum of average measured times for
# all (window, k) queries. Do not sum warmups, rounds, or query wall times again.
aggregate_kcoreq() {
    local log_file="$1"
    local summary

    if ! summary="$(awk -v modes="$MODES" '
        /^\[preprocess_summary\]/ {
            for (i = 2; i <= NF; ++i) {
                split($i, a, "="); if (a[1] == "graph_load_s") load = a[2]
            }
        }
        /^\[query_summary\]/ {
            found++
            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")
                if (a[1] == "num_queries") nq = a[2]
                if (a[1] == "temporal_total_query_s") temporal = a[2]
                if (a[1] == "static_algorithm_total_s") static_alg = a[2]
                if (a[1] == "static_extract_total_s") extract = a[2]
                if (a[1] == "static_total_query_s") static_total = a[2]
            }
        }
        END {
            if (found != 1 || nq == "") exit 1
            printf "[total] queries=%s\n", nq
            if (modes ~ /(^|,)temporal(,|$)/)
                printf "[total] temporal_kcoreq_s=%.9f\n", temporal
            if (modes ~ /(^|,)static(,|$)/) {
                printf "[total] static_algorithm_s=%.9f\n", static_alg
                printf "[total] static_extract_s=%.9f\n", extract
                printf "[total] static_kcoreq_s=%.9f\n", static_total
            }
            printf "[total] graph_load_s=%.9f\n", load
        }
    ' "$log_file")"; then
        echo "[Error] Missing or invalid [query_summary] in $log_file" >&2
        return 1
    fi

    {
        echo ""
        echo "========== Total Query Time =========="
        printf '%s\n' "$summary"
        echo "======================================"
    } >> "$log_file"

    echo "$summary"
}

run_dataset() {
    local dataset="$1"
    local name
    name="$(get_graph_name "$dataset")"
    local dir="$DATASET_DIR/$dataset"
    local input="$dir/timestamp.bin"
    local windows="$dir/timestamp_query.txt"
    local ks="$dir/kcore_k.txt"
    local log="$LOG_DIR/$name.log"

    for file in "$input" "$windows" "$ks"; do
        if [[ ! -s "$file" ]]; then
            echo "[Error] $name: missing or empty input $file" >&2
            return 1
        fi
    done

    echo "[Run] $name (modes=$MODES, rounds=$ROUNDS, warmup=$WARMUP_ROUNDS)"

    # Log file is overwritten on rerun, matching the existing SCC script.
    # stdout/stderr include individual query measurements and the C++ summary.
    if ! "$BIN" \
        --graph_type=timestamp \
        --graph_name="$name" \
        --input="$input" \
        --format=bin \
        --query_file="$windows" \
        --k_file="$ks" \
        --rounds="$ROUNDS" \
        --warmup_rounds="$WARMUP_ROUNDS" \
        --bidirectional="$BIDIRECTIONAL" \
        --modes="$MODES" \
        --kcore_k_impl="$KCORE_IMPL" \
        --kcore_k_sample_slack="$KCORE_SAMPLE_SLACK" \
        > "$log" 2>&1; then
        echo "[Error] $name: benchmark failed; see $log" >&2
        return 1
    fi

    aggregate_kcoreq "$log"
    echo "[Done] $name -> $log"
}

failures=0
for i in "${!DATASETS[@]}"; do
    dataset="${DATASETS[$i]}"
    echo "[$((i + 1))/${#DATASETS[@]}] Processing $dataset..."
    if ! run_dataset "$dataset"; then
        ((failures += 1))
    fi
done

echo "[Done] KCoreQ pass finished. failures=$failures logs=$LOG_DIR"
if (( failures > 0 )); then
    exit 1
fi
