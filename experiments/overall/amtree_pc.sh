
#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(realpath "$SCRIPT_DIR/../..")"

BIN_DIR="$ROOT_DIR/build/baselines"
LOG_DIR="$SCRIPT_DIR/log/amtree_pc"

REPEAT=100

# ============================================================
# Models
# ============================================================

MODELS=(
    timestamp
#    interval
)

# ============================================================
# Datasets
# ============================================================

DATASETS=(
 #   growth
  #  youtube
   # stackoverflow
   # reddit
    btc-stream
   ## bitcoin
   # wikipedia
   # reference
)

mkdir -p "$LOG_DIR"

# ============================================================
# Run benchmarks
# ============================================================

for model in "${MODELS[@]}"; do

    BIN="$BIN_DIR/am_tree_pc_$model"

    if [[ ! -x "$BIN" ]]; then
        echo "[Error] Executable not found: $BIN" >&2
        exit 1
    fi

    if [[ "$model" == "timestamp" ]]; then
        MODE="lazy-stitch"
    else
        MODE="lazy-perch"
    fi

    mkdir -p "$LOG_DIR/$model"

    for dataset in "${DATASETS[@]}"; do

        DATASET_PATH="$DATASET_DIR/$dataset"

        GRAPH_FILE="$DATASET_PATH/$model.txt"
        QUERY_FILE="$DATASET_PATH/${model}_query.txt"
        PAIRS_FILE="$DATASET_PATH/pc_pairs.txt"

        LOG_FILE="$LOG_DIR/$model/$dataset.log"

        for f in "$GRAPH_FILE" "$QUERY_FILE" "$PAIRS_FILE"; do
            if [[ ! -s "$f" ]]; then
                echo "[Error] Missing or empty file: $f" >&2
                exit 1
            fi
        done

        echo "========================================"
        echo "[AM-tree PC] Dataset: $dataset"
        echo "[AM-tree PC] Model: $model"
        echo "[AM-tree PC] Method: $MODE"
        echo "[AM-tree PC] Repeats: $REPEAT"
        echo "========================================"

        "$BIN" \
            --graph "$GRAPH_FILE" \
            --queries "$QUERY_FILE" \
            --pairs "$PAIRS_FILE" \
            --mode "$MODE" \
            --repeat "$REPEAT" \
            2>&1 | tee "$LOG_FILE"

        echo "[Done] $dataset / $model"
        echo
    done
done

echo "[Done] All AM-tree PC benchmarks finished."
