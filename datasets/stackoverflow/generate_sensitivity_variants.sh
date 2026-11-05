#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DATASET_PATH="$DATASET_DIR/stackoverflow"
TIMESTAMP_TXT_FILE="$DATASET_PATH/timestamp.txt"
TOOLS_DIR="$SCRIPT_DIR/../tools"

if [[ ! -s "$TIMESTAMP_TXT_FILE" ]]; then
    echo "[Error] Missing $TIMESTAMP_TXT_FILE" >&2
    exit 1
fi

RATIOS=(0.8 0.4 0.2 0.1)

# ============================================================
# Generate four interval graphs in a single streaming pass
# ============================================================

python3 "$TOOLS_DIR/generate_interval_variants.py" \
    "$TIMESTAMP_TXT_FILE" \
    --out-dir "$DATASET_PATH" \
    --chunk-rows 1000000 \
    --seed 42

# ============================================================
# Generate timestamp queries and interval binary files
# ============================================================

for ratio in "${RATIOS[@]}"; do

    # Timestamp queries
    QUERY_FILE="$DATASET_PATH/timestamp_query${ratio}.txt"

    if [[ -s "$QUERY_FILE" ]]; then
        echo "[Skip] $QUERY_FILE"
    else
        echo "[Query] Generating ratio=$ratio..."

        python3 "$TOOLS_DIR/generate_timestamp_queries.py" \
            "$TIMESTAMP_TXT_FILE" \
            -r "$ratio" \
            -n 20 \
            -o "$QUERY_FILE"
    fi

    # Interval TXT -> BIN
    INTERVAL_TXT="$DATASET_PATH/interval${ratio}.txt"
    INTERVAL_BIN="$DATASET_PATH/interval${ratio}.bin"

    if [[ -s "$INTERVAL_BIN" ]]; then
        echo "[Skip] $INTERVAL_BIN"
    else
        echo "[Convert] $INTERVAL_TXT -> $INTERVAL_BIN"

        python3 "$TOOLS_DIR/interval_txt_to_bin.py" \
            "$INTERVAL_TXT" \
            "$INTERVAL_BIN"
    fi

done

echo "[Done] Sensitivity datasets ready: stackoverflow"