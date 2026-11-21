#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATASET_DIR="$(realpath "$DATASET_DIR")"
BIN="${BIN:-$SCRIPT_DIR/../../build/benchmark/run_earliest_arrival}"
LOG_DIR="${LOG_DIR:-$SCRIPT_DIR/log/timestamp_ours_ea}"
NUM_SOURCES="${NUM_SOURCES:-10}"
ROUNDS="${ROUNDS:-3}"
WARMUP_ROUNDS="${WARMUP_ROUNDS:-1}"
BIDIRECTIONAL="${BIDIRECTIONAL:-true}"
EA_START_TIME="${EA_START_TIME:-0}"  # Fixed departure time; no query file.
EA_CHECK="${EA_CHECK:-false}"

mkdir -p "$LOG_DIR"
if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    exit 1
fi

run_dataset() {
    local idx="$1" total="$2" name="$3" dir="$4"
    local graph_file="$DATASET_DIR/$dir/timestamp.bin"
    local sources_file="$DATASET_DIR/$dir/sources.txt"
    local log_file="$LOG_DIR/$name.log"

    for file in "$graph_file" "$sources_file"; do
        if [[ ! -s "$file" ]]; then
            echo "[Error] $name: missing or empty file $file" >&2
            return 1
        fi
    done

    echo "[$idx/$total] Running $name (EA, start=$EA_START_TIME, sources=$NUM_SOURCES)..."

    if ! "$BIN" \
        --graph_type=timestamp \
        --graph_name="$name" \
        --input="$graph_file" \
        --format=bin \
        --ea_start_time="$EA_START_TIME" \
        --sources_file="$sources_file" \
        --num_sources="$NUM_SOURCES" \
        --rounds="$ROUNDS" \
        --warmup_rounds="$WARMUP_ROUNDS" \
        --bidirectional="$BIDIRECTIONAL" \
        --ea_check="$EA_CHECK" \
        > "$log_file" 2>&1; then
        echo "[Error] $name: benchmark failed; see $log_file" >&2
        return 1
    fi

    # ReportTopKBfs prints the average per-source execution time.
    # Multiply by the actual source count once; there is only one start time.
    local summary
    if ! summary="$(awk '
        $1 == "[temporal_ea]" && $2 == "graph_type=timestamp" {
            headers++
            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")
                if (a[1] == "num_sources") ns = a[2] + 0
            }
        }
        $1 == "[temporal_ea]" && $2 ~ /^avg_time_s=/ {
            summaries++
            split($2, a, "=")
            if (a[2] !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/)
                invalid = 1
            avg = a[2] + 0
        }
        END {
            if (headers != 1 || summaries != 1 || ns <= 0 || invalid) exit 1
            printf "[total] ea_s=%.9f\n[total] sources=%d\n", avg * ns, ns
        }
    ' "$log_file")"; then
        echo "[Error] $name: missing/inconsistent [temporal_ea] avg_time_s in $log_file" >&2
        return 1
    fi

    {
        echo
        echo "========== Total Source Time =========="
        printf '%s\n' "$summary"
        echo "======================================="
    } >> "$log_file"

    echo "[$idx/$total] Finished $name: $(sed -n 's/^\[total\] ea_s=//p' <<< "$summary") s -> $log_file"
}

# Same dataset order and enabled datasets as your interval script.
run_dataset 1 8 "flickr-growth" "growth"
run_dataset 2 8 "youtube-growth" "youtube"
run_dataset 3 8 "stackoverflow" "stackoverflow"
run_dataset 4 8 "reddit-reply" "reddit"
run_dataset 5 8 "btc-stream" "btc-stream"
run_dataset 6 8 "bitcoin" "bitcoin"
run_dataset 7 8 "wikipedia" "wikipedia"
run_dataset 8 8 "reference" "reference"

echo "[Done] All datasets finished."
