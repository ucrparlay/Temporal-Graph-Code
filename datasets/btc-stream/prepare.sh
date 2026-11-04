#!/bin/bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DATASET_PATH="$DATASET_DIR/btc-stream"

ORIGINAL_BIN_FILE="$DATASET_PATH/original.bin"
ORIGINAL_TXT_FILE="$DATASET_PATH/original.txt"
TIMESTAMP_TXT_FILE="$DATASET_PATH/timestamp.txt"
TIMESTAMP_BIN_FILE="$DATASET_PATH/timestamp.bin"
INTERVAL_TXT_FILE="$DATASET_PATH/interval.txt"
INTERVAL_BIN_FILE="$DATASET_PATH/interval.bin"
QUERY_FILE="$DATASET_PATH/timestamp_query.txt"
SOURCES_FILE="$DATASET_PATH/sources.txt"
INTERVAL_QUERY_FILE="$DATASET_PATH/interval_query.txt"
KAIROS_TOOLS_DIR="$(realpath "$SCRIPT_DIR/../../baselines/kairos/kairos-tools")"
KAIROS_CONVERTER_SRC="$KAIROS_TOOLS_DIR/wghTemporalSNAPtoAdj.cpp"
KAIROS_CONVERTER="$KAIROS_TOOLS_DIR/wghTemporalSNAPtoAdj"
KAIROS_SNAP_FILE="$DATASET_PATH/interval.txt.snap"
KAIROS_LIGRA_FILE="$KAIROS_SNAP_FILE.ligra"
KAIROS_SYMMETRIC_FILE="$KAIROS_SNAP_FILE.ligra.symmetric"
PC_PAIRS_FILE="$DATASET_PATH/pc_pairs.txt"

mkdir -p "$DATASET_PATH"

# Download
if [ -f "$ORIGINAL_BIN_FILE" ]; then
    echo "[Skip] BTC-Stream dataset already downloaded."
else
    echo "[Download] BTC-Stream dataset..."

    hf download DynamicGraphsProvider/GraphTide \
        signal_graphs/btc_stream_unweighted.bin \
        --repo-type dataset \
        --local-dir "$DATASET_PATH"

    mv "$DATASET_PATH/signal_graphs/btc_stream_unweighted.bin" \
        "$ORIGINAL_BIN_FILE"

    rm -rf "$DATASET_PATH/signal_graphs"
fi

# Convert original BIN to TXT
if [ -f "$ORIGINAL_TXT_FILE" ]; then
    echo "[Skip] $ORIGINAL_TXT_FILE already exists."
else
    echo "[Convert] Converting original BIN to TXT..."
    python3 "$SCRIPT_DIR/../tools/timestamp_bin_to_txt.py" \
        "$ORIGINAL_BIN_FILE" \
        "$ORIGINAL_TXT_FILE"
fi

# Discretize timestamps
if [ -f "$TIMESTAMP_TXT_FILE" ]; then
    echo "[Skip] $TIMESTAMP_TXT_FILE already exists."
else
    echo "[Convert] Discretizing timestamps..."
    python3 "$SCRIPT_DIR/../tools/discretize_timestamp.py" \
        "$ORIGINAL_TXT_FILE" \
        "$TIMESTAMP_TXT_FILE"
fi

# Convert timestamp TXT to BIN
if [ -f "$TIMESTAMP_BIN_FILE" ]; then
    echo "[Skip] $TIMESTAMP_BIN_FILE already exists."
else
    echo "[Convert] Converting timestamp TXT to BIN..."
    python3 "$SCRIPT_DIR/../tools/timestamp_txt_to_bin.py" \
        "$TIMESTAMP_TXT_FILE" \
        "$TIMESTAMP_BIN_FILE"
fi

# Generate timestamp queries
if [ -f "$QUERY_FILE" ]; then
    echo "[Skip] $QUERY_FILE already exists."
else
    echo "[Query] Generating 20 timestamp queries with ratio 0.8..."
    python3 "$SCRIPT_DIR/../tools/generate_timestamp_queries.py" \
        "$TIMESTAMP_TXT_FILE" \
        -r 0.8 \
        -n 20 \
        -o "$QUERY_FILE"
fi

# Convert timestamp TXT to interval TXT
if [ -f "$INTERVAL_TXT_FILE" ]; then
    echo "[Skip] $INTERVAL_TXT_FILE already exists."
else
    echo "[Convert] Converting timestamp TXT to interval TXT..."
    python3 "$SCRIPT_DIR/../tools/txt_timestamp_to_interval.py" \
        "$TIMESTAMP_TXT_FILE" \
        "$INTERVAL_TXT_FILE"
fi

# Convert interval TXT to BIN
if [ -f "$INTERVAL_BIN_FILE" ]; then
    echo "[Skip] $INTERVAL_BIN_FILE already exists."
else
    echo "[Convert] Converting interval TXT to BIN..."
    python3 "$SCRIPT_DIR/../tools/interval_txt_to_bin.py" \
        "$INTERVAL_TXT_FILE" \
        "$INTERVAL_BIN_FILE"
fi

# Find top-10 highest-degree source vertices
if [ -f "$SOURCES_FILE" ]; then
    echo "[Skip] $SOURCES_FILE already exists."
else
    echo "[Source] Finding top-10 highest-degree vertices..."
    python3 "$SCRIPT_DIR/../tools/find_sources.py" \
        "$TIMESTAMP_TXT_FILE" \
        -n 10 \
        -o "$SOURCES_FILE"
fi

# Generate interval point queries
if [ -f "$INTERVAL_QUERY_FILE" ]; then
    echo "[Skip] $INTERVAL_QUERY_FILE already exists."
else
    echo "[Query] Generating 20 interval point queries..."
    python3 "$SCRIPT_DIR/../tools/generate_interval_queries.py" \
        "$INTERVAL_TXT_FILE" \
        -n 20 \
        -o "$INTERVAL_QUERY_FILE"
fi

# Generate Kairos Ligra files
# Compile converter if missing or outdated
if [ ! -x "$KAIROS_CONVERTER" ] || [ "$KAIROS_CONVERTER_SRC" -nt "$KAIROS_CONVERTER" ]; then
    echo "[Build] Compiling Kairos converter..."
    g++ -O3 -std=c++17 \
        "$KAIROS_CONVERTER_SRC" \
        -o "$KAIROS_CONVERTER"
fi

# Convert interval.txt (u v start end) into SNAP (u v weight start end)
if [ -f "$KAIROS_SNAP_FILE" ]; then
    echo "[Skip] $KAIROS_SNAP_FILE already exists."
else
    echo "[Kairos] Generating weighted interval SNAP..."
    awk 'NF == 4 {print $1, $2, 1, $3, $4}' \
        "$INTERVAL_TXT_FILE" > "$KAIROS_SNAP_FILE"
fi

# Asymmetric Ligra format
if [ -f "$KAIROS_LIGRA_FILE" ]; then
    echo "[Skip] $KAIROS_LIGRA_FILE already exists."
else
    echo "[Kairos] Generating asymmetric Ligra graph..."
    "$KAIROS_CONVERTER" \
        "$KAIROS_SNAP_FILE" \
        "$KAIROS_LIGRA_FILE"
fi

# Symmetric Ligra format
if [ -f "$KAIROS_SYMMETRIC_FILE" ]; then
    echo "[Skip] $KAIROS_SYMMETRIC_FILE already exists."
else
    echo "[Kairos] Generating symmetric Ligra graph..."
    "$KAIROS_CONVERTER" -s \
        "$KAIROS_SNAP_FILE" \
        "$KAIROS_SYMMETRIC_FILE"
fi

# Generate 10 k-core query parameters
KCORE_K_FILE="$DATASET_PATH/kcore_k.txt"

if [ -s "$KCORE_K_FILE" ]; then
    echo "[Skip] $KCORE_K_FILE already exists."
else
    echo "[KCore] Computing full-graph max k and generating 10 values..."
    python3 "$SCRIPT_DIR/../tools/generate_kcore_k.py" \
        "$TIMESTAMP_TXT_FILE" \
        -n 10 \
        --seed 42 \
        -o "$KCORE_K_FILE"
fi

# Generate 10000 random vertex pairs for PC queries
if [ -s "$PC_PAIRS_FILE" ]; then
    echo "[Skip] $PC_PAIRS_FILE already exists."
else
    echo "[PC] Generating 10000 random vertex pairs..."
    python3 "$SCRIPT_DIR/../tools/generate_pc_pairs.py" \
        "$TIMESTAMP_TXT_FILE" \
        -n 10000 \
        --seed 42 \
        -o "$PC_PAIRS_FILE"
fi

echo "[Done] BTC-Stream dataset is ready."