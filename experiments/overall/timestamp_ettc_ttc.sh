#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATASET_DIR="$(realpath "$DATASET_DIR")"

BIN="${BIN:-$SCRIPT_DIR/../../baselines/ettc/ettc}"
LOG_DIR="${LOG_DIR:-$SCRIPT_DIR/log/timestamp_ettc}"

ROUNDS="${ROUNDS:-1}"
WARMUP_ROUNDS="${WARMUP_ROUNDS:-0}"
TIMEOUT="${TIMEOUT:-5000}"

mkdir -p "$LOG_DIR"

if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    exit 1
fi

run_dataset() {
    local idx="$1" total="$2" name="$3" dir="$4"

    local graph_file="$DATASET_DIR/$dir/timestamp.txt"
    local query_file="$DATASET_DIR/$dir/ttc_query.txt"
    local log_file="$LOG_DIR/$name.log"
    local output_prefix="$LOG_DIR/$name"

    if [[ ! -s "$graph_file" ]]; then
        echo "[Error] Missing or empty file: $graph_file" >&2
        return 1
    fi

    # Generate a single delta query:
    # delta = floor((max_timestamp - min_timestamp) / 10).
    #
    # Regenerate if the input graph has changed.
    if [[ ! -s "$query_file" || "$graph_file" -nt "$query_file" ]]; then
        echo "[$idx/$total] Generating TTC query for $name..."

        local delta

        delta="$(awk '
            NF != 3 {
                invalid = 1
                exit 1
            }

            NR == 1 {
                min_t = max_t = $3 + 0
            }

            {
                t = $3 + 0

                if (t < min_t) min_t = t
                if (t > max_t) max_t = t
            }

            END {
                if (NR == 0 || invalid) exit 1
                printf "%.0f\n", int((max_t - min_t) / 10)
            }
        ' "$graph_file")"

        printf '%s\n' "$delta" > "$query_file"
    fi

    local delta
    delta="$(cat "$query_file")"

    if [[ ! "$delta" =~ ^[0-9]+$ ]]; then
        echo "[Error] Invalid delta: $query_file" >&2
        return 1
    fi

    echo "[$idx/$total] Running $name (ETTC, delta=$delta)..."

    if timeout "$TIMEOUT" "$BIN" \
        "$graph_file" \
        "$query_file" \
        "$output_prefix" \
        "$WARMUP_ROUNDS" \
        "$ROUNDS" \
        > "$log_file" 2>&1; then

        local result
        result="$(sed -n 's/^\[total\] ttc_s=//p' "$log_file")"

        echo "[$idx/$total] Finished $name: $result s -> $log_file"

    else
        local status=$?

        if [[ "$status" -eq 124 ]]; then
            echo "[status] OOT" >> "$log_file"
            echo "[$idx/$total] $name: OOT"
        else
            echo "[status] ERROR=$status" >> "$log_file"
            echo "[Error] $name: see $log_file" >&2
            return 1
        fi
    fi
}

run_dataset 1 8 "flickr-growth"  "growth"
run_dataset 2 8 "youtube-growth" "youtube"
run_dataset 3 8 "stackoverflow"  "stackoverflow"
run_dataset 4 8 "reddit-reply"   "reddit"
run_dataset 5 8 "btc-stream"      "btc-stream"
run_dataset 6 8 "bitcoin"         "bitcoin"
run_dataset 7 8 "wikipedia"       "wikipedia"
run_dataset 8 8 "reference"       "reference"

echo "[Done] All datasets finished."