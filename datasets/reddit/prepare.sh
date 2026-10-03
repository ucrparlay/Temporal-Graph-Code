set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DATASET_PATH="$DATASET_DIR/reddit"

ARCHIVE_FILE="$DATASET_PATH/temporal-reddit-reply"
ORIGINAL_FILE="$DATASET_PATH/original.txt"
TIMESTAMP_TXT_FILE="$DATASET_PATH/timestamp.txt"
TIMESTAMP_BIN_FILE="$DATASET_PATH/timestamp.bin"
QUERY_FILE="$DATASET_PATH/timestamp_query.txt"

FILE_ID="1JCiDApvzOml1adq1tKUiWe8KsBmqarbM"

mkdir -p "$DATASET_PATH"

# Download
if [ -f "$ARCHIVE_FILE" ] || [ -f "$ORIGINAL_FILE" ]; then
    echo "[Skip] Reddit dataset already downloaded."
else
    echo "[Download] Reddit dataset..."
    gdown "$FILE_ID" -O "$ARCHIVE_FILE"
fi

# Decompress
if [ -f "$ORIGINAL_FILE" ]; then
    echo "[Skip] $ORIGINAL_FILE already exists."
else
    echo "[Decompress] Creating $ORIGINAL_FILE..."

    EXTRACT_DIR="$DATASET_PATH/extracted"
    rm -rf "$EXTRACT_DIR"
    mkdir -p "$EXTRACT_DIR"

    unzip -q "$ARCHIVE_FILE" -d "$EXTRACT_DIR"

    mv "$EXTRACT_DIR/temporal-reddit-reply/temporal-reddit-reply.txt" \
        "$ORIGINAL_FILE"

    rm -rf "$EXTRACT_DIR"
fi

# Discretize timestamps
if [ -f "$TIMESTAMP_TXT_FILE" ]; then
    echo "[Skip] $TIMESTAMP_TXT_FILE already exists."
else
    echo "[Convert] Discretizing timestamps..."
    python3 "$SCRIPT_DIR/../tools/discretize_timestamp.py" \
        "$ORIGINAL_FILE" \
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

echo "[Done] Reddit dataset is ready."