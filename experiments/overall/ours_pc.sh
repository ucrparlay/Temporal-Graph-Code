
#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(realpath "$SCRIPT_DIR/../..")"

BIN="${PC_BIN:-$ROOT_DIR/build/benchmark/run_pc}"
LOG_DIR="${PC_LOG_DIR:-$SCRIPT_DIR/log/ours_pc}"

# ============================================================
# Benchmark settings
# ============================================================

PC_MODES="${PC_MODES:-temporal,static}"
PC_ROUNDS="${PC_ROUNDS:-5}"
PC_WARMUP="${PC_WARMUP:-1}"
PC_SAVE_ANSWERS="${PC_SAVE_ANSWERS:-1}"


# ============================================================
# Models
# ============================================================

MODELS=(
    timestamp
 #   interval
#    interval_cpam
)

# ============================================================
# Datasets
# ============================================================

DATASETS=(
#    growth
    youtube
#    stackoverflow
#    reddit
#    btc-stream
#    bitcoin
#    wikipedia
 #   reference
)

# ============================================================
# Check executable
# ============================================================

if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    echo "Build with: cmake --build build --target pc_benchmark -j2" >&2
    exit 1
fi

mkdir -p "$LOG_DIR"

# ============================================================
# Run benchmarks
# ============================================================

for model in "${MODELS[@]}"; do

    GRAPH_TYPE="$model"
    MODES="$PC_MODES"
    CONTAINER=""

    case "$model" in
        timestamp)
            GRAPH_TYPE="timestamp"
            FORMAT="txt"
            ;;
        interval)
            GRAPH_TYPE="interval"
            FORMAT="iv_tsv"
            CONTAINER="interval_tree"
            ;;
        interval_cpam)
            GRAPH_TYPE="interval"
            FORMAT="iv_tsv"
            CONTAINER="cpam"
            MODES="static"
            ;;
        *)
            echo "[Error] Unknown model: $model" >&2
            exit 1
            ;;
    esac

    mkdir -p "$LOG_DIR/$model"
    mkdir -p "$LOG_DIR/answers/$model"

    for dataset in "${DATASETS[@]}"; do

        DATASET_PATH="$DATASET_DIR/$dataset"

        GRAPH_FILE="$DATASET_PATH/$GRAPH_TYPE.txt"
        QUERY_FILE="$DATASET_PATH/${GRAPH_TYPE}_query.txt"
        PAIRS_FILE="$DATASET_PATH/pc_pairs.txt"

        LOG_FILE="$LOG_DIR/$model/$dataset.log"
        ANSWERS_PREFIX="$LOG_DIR/answers/$model/$dataset"

        for f in "$GRAPH_FILE" "$QUERY_FILE" "$PAIRS_FILE"; do
            if [[ ! -s "$f" ]]; then
                echo "[Error] Missing or empty file: $f" >&2
                exit 1
            fi
        done

        echo "========================================"
        echo "[PC] Dataset: $dataset"
        echo "[PC] Model: $model"
        echo "[PC] Graph type: $GRAPH_TYPE"
        echo "[PC] Container: ${CONTAINER:-default}"
        echo "[PC] Modes: $MODES"
        echo "[PC] Rounds: $PC_ROUNDS"
        echo "[PC] Warmup: $PC_WARMUP"
        echo "========================================"

        ARGS=(
            --graph_name="$dataset"
            --graph_type="$GRAPH_TYPE"
            --input="$GRAPH_FILE"
            --format="$FORMAT"
            --query_file="$QUERY_FILE"
            --pc_pairs_file="$PAIRS_FILE"
            --modes="$MODES"
            --bidirectional=true
            --verify_modes=true
            --rounds="$PC_ROUNDS"
            --warmup_rounds="$PC_WARMUP"
        )

        if [[ -n "$CONTAINER" ]]; then
            ARGS+=(
                --interval_container="$CONTAINER"
            )
        fi

        if [[ "$PC_SAVE_ANSWERS" == "1" ]]; then
            ARGS+=(
                --answers_prefix="$ANSWERS_PREFIX"
            )
        fi

        "$BIN" "${ARGS[@]}" 2>&1 | tee "$LOG_FILE"

        echo "[Done] $dataset / $model"
        echo
    done
done

echo "[Done] All PC benchmarks finished."
