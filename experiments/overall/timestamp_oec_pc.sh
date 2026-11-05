#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(realpath "$SCRIPT_DIR/../..")"

BIN="$ROOT_DIR/build/baselines/oec_pc"
LOG_DIR="$SCRIPT_DIR/log/oec_pc/timestamp"

REPEAT=100
MODE="new"
MODEL="timestamp"

DATASETS=(
    growth
    youtube
    stackoverflow
    reddit
    btc-stream
    bitcoin
    wikipedia
    reference
)

mkdir -p "$LOG_DIR"


if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    exit 1
fi


for dataset in "${DATASETS[@]}"; do

    DATASET_PATH="$DATASET_DIR/$dataset"

    GRAPH_FILE="$DATASET_PATH/timestamp.txt"
    QUERY_FILE="$DATASET_PATH/timestamp_query.txt"
    PAIRS_FILE="$DATASET_PATH/pc_pairs.txt"

    LOG_FILE="$LOG_DIR/$dataset.log"

    for f in "$GRAPH_FILE" "$QUERY_FILE" "$PAIRS_FILE"; do
        if [[ ! -s "$f" ]]; then
            echo "[Error] Missing or empty file: $f" >&2
            exit 1
        fi
    done

    echo "========================================"
    echo "[OEC-Forest PC] Dataset: $dataset"
    echo "[OEC-Forest PC] Model: $MODEL"
    echo "[OEC-Forest PC] Method: $MODE"
    echo "[OEC-Forest PC] Repeats: $REPEAT"
    echo "========================================"

    "$BIN" \
        --graph "$GRAPH_FILE" \
        --queries "$QUERY_FILE" \
        --pairs "$PAIRS_FILE" \
        --mode "$MODE" \
        --repeat "$REPEAT" \
        2>&1 | tee "$LOG_FILE"

    echo "[Done] $dataset / $MODEL"
    echo
done

echo "[Done] All OEC-Forest PC benchmarks finished."