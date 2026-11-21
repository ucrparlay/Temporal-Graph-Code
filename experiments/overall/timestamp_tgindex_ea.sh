#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATASET_DIR="$(realpath "$DATASET_DIR")"
BIN="${BIN:-$SCRIPT_DIR/../../baselines/tgindex/build_adapter/run_tgindex_ea}"
LOG_DIR="${LOG_DIR:-$SCRIPT_DIR/log/timestamp_tgindex_ea}"
NUM_SOURCES="${NUM_SOURCES:-10}"
ROUNDS="${ROUNDS:-3}"
WARMUP_ROUNDS="${WARMUP_ROUNDS:-1}"
BIDIRECTIONAL="${BIDIRECTIONAL:-true}"
TGLIB_CHECK="${TGLIB_CHECK:-false}"
TGLIB_CHECK_SOURCES="${TGLIB_CHECK_SOURCES:-0}"
TGINDEX_K="${TGINDEX_K:-256}"
TGINDEX_BLOCK_SIZE="${TGINDEX_BLOCK_SIZE:-2048}"
TGINDEX_HASH_SIZE="${TGINDEX_HASH_SIZE:-8}"
export OMP_NUM_THREADS="${OMP_NUM_THREADS:-96}"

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

    echo "[$idx/$total] Running $name (TGIndex SubStream + TimeSkip EA, $NUM_SOURCES sources)..."
    if ! "$BIN" \
        --graph_type=timestamp \
        --graph_name="$name" \
        --input="$graph_file" \
        --format=bin \
        --ea_start_time=0 \
        --sources_file="$sources_file" \
        --num_sources="$NUM_SOURCES" \
        --rounds="$ROUNDS" \
        --warmup_rounds="$WARMUP_ROUNDS" \
        --bidirectional="$BIDIRECTIONAL" \
        --tglib_check="$TGLIB_CHECK" \
        --tglib_check_sources="$TGLIB_CHECK_SOURCES" \
        --top_sources=0 \
        --tgindex_k="$TGINDEX_K" \
        --tgindex_block_size="$TGINDEX_BLOCK_SIZE" \
        --tgindex_hash_size="$TGINDEX_HASH_SIZE" \
        --tgindex_output_prefix="$LOG_DIR/$name" \
        > "$log_file" 2>&1; then
        echo "[Error] $name: benchmark failed; see $log_file" >&2
        return 1
    fi

    local summary
    if ! summary="$(awk '
        $1 == "[tglib_ea]" && $2 == "graph_type=timestamp" {
            headers++
            for (i=2; i<=NF; ++i) {
                split($i, a, "=")
                if (a[1] == "num_sources") ns = a[2] + 0
            }
        }
        $1 == "[tglib_ea]" && $2 ~ /^avg_time_s=/ {
            summaries++
            split($2, a, "=")
            if (a[2] !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/)
                invalid=1
            avg=a[2]+0
        }
        END {
            if (headers!=1 || summaries!=1 || ns<=0 || invalid) exit 1
            printf "[total] ea_s=%.9f\n[total] sources=%d\n", avg*ns, ns
        }
    ' "$log_file")"; then
        echo "[Error] $name: missing/inconsistent [tglib_ea] avg_time_s: $log_file" >&2
        return 1
    fi
    {
        echo
        echo "========== Total Source Time =========="
        printf '%s\n' "$summary"
        echo "======================================="
    } >> "$log_file"
    echo "[$idx/$total] Finished $name: $(sed -n 's/^\[total\] ea_s=//p' <<< "$summary") s"
}

# Safe first test; select more datasets with DATASETS="growth youtube ...".
for dataset in ${DATASETS:-youtube}; do
    case "$dataset" in
       # growth) run_dataset 1 8 "flickr-growth" "growth" ;;
        youtube) run_dataset 2 8 "youtube-growth" "youtube" ;;
     #   stackoverflow) run_dataset 3 8 "stackoverflow" "stackoverflow" ;;
      #  reddit) run_dataset 4 8 "reddit-reply" "reddit" ;;
       # btc-stream) run_dataset 5 8 "btc-stream" "btc-stream" ;;
       # bitcoin) run_dataset 6 8 "bitcoin" "bitcoin" ;;
       # wikipedia) run_dataset 7 8 "wikipedia" "wikipedia" ;;
       # reference) run_dataset 8 8 "reference" "reference" ;;
        *) echo "[Error] Unknown dataset: $dataset" >&2; exit 1 ;;
    esac
done

echo "[Done] TGIndex EA datasets finished."
