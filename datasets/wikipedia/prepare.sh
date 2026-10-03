set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DATASET_PATH="$DATASET_DIR/wikipedia"

ORIGINAL_BIN_FILE="$DATASET_PATH/original.bin"
ORIGINAL_TXT_FILE="$DATASET_PATH/original.txt"
INTERVAL_TXT_FILE="$DATASET_PATH/interval.txt"
TIMESTAMP_TXT_FILE="$DATASET_PATH/timestamp.txt"
TIMESTAMP_BIN_FILE="$DATASET_PATH/timestamp.bin"
QUERY_FILE="$DATASET_PATH/timestamp_query.txt"

mkdir -p "$DATASET_PATH"

# Download
if [ -f "$ORIGINAL_BIN_FILE" ]; then
    echo "[Skip] Wikipedia dataset already downloaded."
else
    echo "[Download] Wikipedia dataset..."

    hf download DynamicGraphsProvider/GraphTide \
        update_graphs/wikipedia.bin \
        --repo-type dataset \
        --local-dir "$DATASET_PATH"

    mv "$DATASET_PATH/update_graphs/wikipedia.bin" \
        "$ORIGINAL_BIN_FILE"

    rm -rf "$DATASET_PATH/update_graphs"
fi

# Convert interval BIN to TXT
if [ -f "$ORIGINAL_TXT_FILE" ]; then
    echo "[Skip] $ORIGINAL_TXT_FILE already exists."
else
    echo "[Convert] Converting interval BIN to TXT..."
    python3 "$SCRIPT_DIR/../tools/interval_bin_to_txt.py" \
        "$ORIGINAL_BIN_FILE" \
        "$ORIGINAL_TXT_FILE"
fi

# Discretize interval timestamps
if [ -f "$INTERVAL_TXT_FILE" ]; then
    echo "[Skip] $INTERVAL_TXT_FILE already exists."
else
    echo "[Convert] Discretizing interval timestamps..."
    python3 "$SCRIPT_DIR/../tools/discretize_interval.py" \
        "$ORIGINAL_TXT_FILE" \
        "$INTERVAL_TXT_FILE"
fi

# Convert interval TXT to timestamp TXT
if [ -f "$TIMESTAMP_TXT_FILE" ]; then
    echo "[Skip] $TIMESTAMP_TXT_FILE already exists."
else
    echo "[Convert] Converting interval TXT to timestamp TXT..."
    awk '{print $1, $2, $3}' \
        "$INTERVAL_TXT_FILE" > "$TIMESTAMP_TXT_FILE"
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

echo "[Done] Wikipedia dataset is ready."