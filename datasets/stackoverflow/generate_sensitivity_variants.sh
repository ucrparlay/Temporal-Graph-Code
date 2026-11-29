#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DATASET_PATH="$DATASET_DIR/stackoverflow"
TIMESTAMP_TXT_FILE="$DATASET_PATH/timestamp.txt"
TOOLS_DIR="$SCRIPT_DIR/../tools"

KAIROS_TOOLS_DIR="$(realpath "$SCRIPT_DIR/../../baselines/kairos/kairos-tools")"
KAIROS_CONVERTER_SRC="$KAIROS_TOOLS_DIR/wghTemporalSNAPtoAdj.cpp"
KAIROS_CONVERTER="$KAIROS_TOOLS_DIR/wghTemporalSNAPtoAdj"

if [[ ! -s "$TIMESTAMP_TXT_FILE" ]]; then
    echo "[Error] Missing $TIMESTAMP_TXT_FILE" >&2
    exit 1
fi

RATIOS=(0.8 0.4 0.2 0.1)


missing=0
existing=0

for ratio in "${RATIOS[@]}"; do
    INTERVAL_TXT="$DATASET_PATH/interval${ratio}.txt"

    if [[ -s "$INTERVAL_TXT" ]]; then
        echo "[Skip] $INTERVAL_TXT"
        existing=$((existing + 1))
    else
        missing=$((missing + 1))
    fi
done

if (( missing == 0 )); then
    echo "[Skip] All interval variants already exist."

elif (( existing == 0 )); then
    echo "[Generate] Generating interval variants..."

    python3 "$TOOLS_DIR/generate_interval_variants.py" \
        "$TIMESTAMP_TXT_FILE" \
        --out-dir "$DATASET_PATH" \
        --chunk-rows 1000000 \
        --seed 42

else
    echo "[Error] Some interval variants are missing." >&2
    echo "[Error] Refusing to overwrite existing variants." >&2
    exit 1
fi


if [[ ! -x "$KAIROS_CONVERTER" ||
      "$KAIROS_CONVERTER_SRC" -nt "$KAIROS_CONVERTER" ]]; then

    echo "[Build] Compiling Kairos converter..."

    g++ -O3 -std=c++17 \
        "$KAIROS_CONVERTER_SRC" \
        -o "$KAIROS_CONVERTER"
else
    echo "[Skip] Kairos converter already compiled."
fi


for ratio in "${RATIOS[@]}"; do

    echo "========================================"
    echo "[Ratio] $ratio"
    echo "========================================"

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


    INTERVAL_TXT="$DATASET_PATH/interval${ratio}.txt"
    INTERVAL_BIN="$DATASET_PATH/interval${ratio}.bin"

    if [[ ! -s "$INTERVAL_TXT" ]]; then
        echo "[Error] Missing $INTERVAL_TXT" >&2
        exit 1
    fi

    if [[ -s "$INTERVAL_BIN" ]]; then
        echo "[Skip] $INTERVAL_BIN"
    else
        echo "[Convert] $INTERVAL_TXT -> $INTERVAL_BIN"

        python3 "$TOOLS_DIR/interval_txt_to_bin.py" \
            "$INTERVAL_TXT" \
            "$INTERVAL_BIN"
    fi

    KAIROS_SNAP_FILE="${INTERVAL_TXT}.snap"
    KAIROS_SYMMETRIC_FILE="${KAIROS_SNAP_FILE}.ligra.symmetric"

    if [[ -s "$KAIROS_SYMMETRIC_FILE" ]]; then
        echo "[Skip] $KAIROS_SYMMETRIC_FILE"
        continue
    fi

    if [[ -s "$KAIROS_SNAP_FILE" ]]; then
        echo "[Skip] $KAIROS_SNAP_FILE"
    else
        echo "[Kairos] Generating weighted interval SNAP..."

        awk 'NF == 4 {print $1, $2, 1, $3, $4}' \
            "$INTERVAL_TXT" > "${KAIROS_SNAP_FILE}.tmp"

        mv "${KAIROS_SNAP_FILE}.tmp" \
            "$KAIROS_SNAP_FILE"
    fi

    echo "[Kairos] Generating symmetric Ligra graph..."

    "$KAIROS_CONVERTER" -s \
        "$KAIROS_SNAP_FILE" \
        "${KAIROS_SYMMETRIC_FILE}.tmp"

    if [[ ! -s "${KAIROS_SYMMETRIC_FILE}.tmp" ]]; then
        echo "[Error] Empty Kairos output" >&2
        exit 1
    fi

    mv "${KAIROS_SYMMETRIC_FILE}.tmp" \
        "$KAIROS_SYMMETRIC_FILE"

    echo "[Done] $KAIROS_SYMMETRIC_FILE"

done

echo "[Done] Sensitivity datasets ready: stackoverflow"