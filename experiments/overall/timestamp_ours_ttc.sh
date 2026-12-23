#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATASET_DIR="$(realpath "$DATASET_DIR")"

BIN="${BIN:-$SCRIPT_DIR/../../build/benchmark/run_ttc}"
LOG_DIR="${LOG_DIR:-$SCRIPT_DIR/log/timestamp_ours_ttc}"
ETTC_LOG_DIR="${ETTC_LOG_DIR:-$SCRIPT_DIR/log/timestamp_ettc}"

ROUNDS="${ROUNDS:-1}"
WARMUP_ROUNDS="${WARMUP_ROUNDS:-0}"
TIMEOUT="${TIMEOUT:-5000}"
CHECK_ETTC="${CHECK_ETTC:-false}"

mkdir -p "$LOG_DIR"

if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    exit 1
fi

run_dataset() {
    local idx="$1" total="$2" name="$3" dir="$4"
    local graph_file="$DATASET_DIR/$dir/timestamp.bin"
    # Reuse the exact same delta file as ETTC.
    local query_file="$DATASET_DIR/$dir/ttc_query.txt"
    local log_file="$LOG_DIR/$name.log"
    local output_prefix="$LOG_DIR/$name"

    for file in "$graph_file" "$query_file"; do
        if [[ ! -s "$file" ]]; then
            echo "[Error] Missing or empty file: $file" >&2
            return 1
        fi
    done

    local delta
    if ! delta="$(awk '
        { for (i=1; i<=NF; ++i) {
            if ($i !~ /^[0-9]+$/) exit 1
            value=$i; ++n
        } }
        END { if (n != 1) exit 1; print value }
    ' "$query_file")"; then
        echo "[Error] Expected one non-negative delta: $query_file" >&2
        return 1
    fi

    echo "[$idx/$total] Running $name (ParTG, delta=$delta)..."

    # Do not mistake old counts for a successful current run.
    rm -f "${output_prefix}_0.txt"

    if timeout "$TIMEOUT" "$BIN" \
        --graph_type=timestamp \
        --graph_name="$name" \
        --input="$graph_file" \
        --format=bin \
        --ttc_query_file="$query_file" \
        --ttc_output_prefix="$output_prefix" \
        --bidirectional=false \
        --rounds="$ROUNDS" \
        --warmup_rounds="$WARMUP_ROUNDS" \
        --ttc_check=false \
        > "$log_file" 2>&1; then

        local result
        result="$(sed -n 's/^\[total\] ttc_s=//p' "$log_file")"

        if [[ ! "$result" =~ ^[0-9]+([.][0-9]+)?$ ]] ||
           ! grep -qx '\[total\] queries=1' "$log_file" ||
           [[ ! -s "${output_prefix}_0.txt" ]]; then
            echo "[Error] $name: incomplete results; see $log_file" >&2
            return 1
        fi

        echo "[$idx/$total] Finished $name: $result s -> $log_file"
    else
        local status=$?
        if [[ "$status" -eq 124 ]]; then
            echo "[status] OOT" >> "$log_file"
            echo "[$idx/$total] $name: OOT"
            return 0
        else
            echo "[status] ERROR=$status" >> "$log_file"
            echo "[Error] $name: see $log_file" >&2
            return 1
        fi
    fi

    # Optional comparison, entirely outside the measured query.
    if [[ "$CHECK_ETTC" == true ]]; then
        local ref_file="$ETTC_LOG_DIR/${name}_0.txt"
        local ref_log="$ETTC_LOG_DIR/$name.log"

        # Only compare completed ETTC runs for the same delta.
        if [[ ! -s "$ref_file" || ! -s "$ref_log" ]] ||
           ! grep -qx '\[total\] queries=1' "$ref_log" ||
           ! awk -v d="$delta" '
               $1=="[ettc_query]" && $2=="round=0" &&
               $3=="query=0" && $4=="delta=" d { found=1 }
               END { exit !found }
           ' "$ref_log"; then
            echo "[check] ETTC=SKIPPED (missing or incompatible reference)" >> "$log_file"
            echo "[$idx/$total] $name: ETTC check skipped"
        elif diff -w "$ref_file" "${output_prefix}_0.txt" >> "$log_file" 2>&1; then
            echo "[check] ETTC=PASS" >> "$log_file"
            echo "[$idx/$total] $name: ETTC check passed (M1-M8)"
        else
            echo "[check] ETTC=FAIL" >> "$log_file"
            echo "[Error] $name: motif counts differ; see $log_file" >&2
            return 1
        fi
    fi
}

run_dataset 1 8 "flickr-growth"  "growth"
run_dataset 2 8 "youtube-growth" "youtube"
run_dataset 3 8 "stackoverflow"  "stackoverflow"
run_dataset 4 8 "reddit-reply"   "reddit"
run_dataset 5 8 "btc-stream"    "btc-stream"
run_dataset 6 8 "bitcoin"       "bitcoin"
run_dataset 7 8 "wikipedia"     "wikipedia"
run_dataset 8 8 "reference"     "reference"

echo "[Done] All datasets finished."
