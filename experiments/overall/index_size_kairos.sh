set -euo pipefail
ulimit -s unlimited

export LD_LIBRARY_PATH="$HOME/miniconda3/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN_DIR="$SCRIPT_DIR/../../baselines/kairos/tgdb/build/apps"
LOG_DIR="$SCRIPT_DIR/log/index_size_kairos"

BIN="$BIN_DIR/index_size"

mkdir -p "$LOG_DIR"

if [[ ! -x "$BIN" ]]; then
    echo "[Error] Executable not found: $BIN" >&2
    echo "Build it first:" >&2
    echo "  cmake --build build --target index_size -j16" >&2
    exit 1
fi

# Extract exactly one field from the Kairos output.
get_field() {
    local key="$1"
    local file="$2"

    awk -v prefix="[kairos_size] ${key}=" '
        index($0, prefix) == 1 {
            value = substr($0, length(prefix) + 1)
            count++
        }
        END {
            if (count != 1 || value == "") {
                exit 1
            }
            print value
        }
    ' "$file"
}

run_dataset() {
    local idx="$1"
    local count="$2"
    local name="$3"
    local dir="$4"

    local dataset_path="$DATASET_DIR/$dir"
    local graph_file="$dataset_path/interval.txt.snap.ligra.symmetric"
    local log_file="$LOG_DIR/$name.log"

    local index_bytes index_gib
    local tmp_file rc

    echo
    echo "[$idx/$count] Dataset: $name"

    if [[ ! -f "$graph_file" ]]; then
        echo "[Error] Graph not found: $graph_file" >&2
        return 1
    fi

    # --------------------------------------------------
    # Resume: skip successfully completed datasets.
    # --------------------------------------------------

    if [[ -s "$log_file" ]]; then
        local expected

        for expected in \
            "Dataset: $name" \
            "Graph: $graph_file" \
            "Binary: $BIN"; do

            if ! grep -Fxq "$expected" "$log_file"; then
                echo "[Error] Existing log metadata differs:" >&2
                echo "        $log_file" >&2
                echo "        Missing: $expected" >&2
                return 1
            fi
        done

        if index_bytes=$(get_field "index_bytes" "$log_file") &&
           index_gib=$(get_field "index_gib" "$log_file") &&
           [[ "$index_bytes" =~ ^[0-9]+$ ]] &&
           [[ "$index_gib" =~ ^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$ ]]; then

            echo "[SKIP] Cached result exists."
            echo "[kairos_size] index_bytes=$index_bytes"
            echo "[kairos_size] index_gib=$index_gib"

            return 0
        fi

        echo "[Error] Existing log is incomplete or invalid:" >&2
        echo "        $log_file" >&2
        echo "        Remove it to rerun." >&2
        return 1
    fi

    # --------------------------------------------------
    # Build index and measure memory.
    # --------------------------------------------------

    echo "[RUN] Building Kairos index..."
    echo "[RUN] Graph: $graph_file"

    tmp_file=$(mktemp "${log_file}.tmp.XXXXXX")

    {
        echo "========== Kairos Index Size =========="
        echo "Dataset: $name"
        echo "Graph: $graph_file"
        echo "Binary: $BIN"
        echo "Measurement: CSR load + TemporalGraphV2 build"
        echo "Algorithm: None"
        echo "======================================="
        echo
    } > "$tmp_file"

    if "$BIN" "$graph_file" >> "$tmp_file" 2>&1; then
        rc=0
    else
        rc=$?
    fi

    if (( rc != 0 )); then
        {
            echo
            echo "[kairos_size] failed_exit_code=$rc"
        } >> "$tmp_file"

        mv "$tmp_file" "${log_file}.failed"

        echo "[Error] $name failed (exit $rc)." >&2
        echo "[Error] See ${log_file}.failed" >&2
        return 1
    fi

    # --------------------------------------------------
    # Validate measurements before committing log.
    # --------------------------------------------------

    if ! index_bytes=$(get_field "index_bytes" "$tmp_file") ||
       ! index_gib=$(get_field "index_gib" "$tmp_file"); then

        mv "$tmp_file" "${log_file}.failed"
        echo "[Error] Missing index size output for $name" >&2
        return 1
    fi

    if [[ ! "$index_bytes" =~ ^[0-9]+$ ]] ||
       [[ ! "$index_gib" =~ ^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$ ]]; then

        mv "$tmp_file" "${log_file}.failed"
        echo "[Error] Invalid index size output for $name" >&2
        return 1
    fi

    {
        echo
        echo "========== Index Size Summary =========="
        echo "[total] index_bytes=$index_bytes"
        echo "[total] index_gib=$index_gib"
        echo "========================================"
    } >> "$tmp_file"

    # Commit only a fully successful measurement.
    mv "$tmp_file" "$log_file"

    rm -f "${log_file}.failed"

    echo "[DONE] $name"
    echo "[kairos_size] index_bytes=$index_bytes"
    echo "[kairos_size] index_gib=$index_gib"
    echo "[LOG] $log_file"
}

# ------------------------------------------------------
# Dataset selection.
#
# With no arguments, run all 8 datasets.
# With arguments, run only selected datasets.
# ------------------------------------------------------

if (( $# > 0 )); then
    DATASETS=("$@")
else
    DATASETS=(
        flickr-growth
        youtube-growth
        stackoverflow
        reddit-reply
        btc-stream
        bitcoin
        wikipedia
        reference
    )
fi

COUNT="${#DATASETS[@]}"
IDX=0

for name in "${DATASETS[@]}"; do
    case "$name" in
        flickr-growth)
            dir="growth"
            ;;
        youtube-growth)
            dir="youtube"
            ;;
        stackoverflow)
            dir="stackoverflow"
            ;;
        reddit-reply)
            dir="reddit"
            ;;
        btc-stream)
            dir="btc-stream"
            ;;
        bitcoin)
            dir="bitcoin"
            ;;
        wikipedia)
            dir="wikipedia"
            ;;
        reference)
            dir="reference"
            ;;
        *)
            echo "[Error] Unknown dataset: $name" >&2
            exit 1
            ;;
    esac

    IDX=$((IDX + 1))
    run_dataset "$IDX" "$COUNT" "$name" "$dir"
done

echo
echo "[Done] All selected datasets finished."
echo "[Done] Logs: $LOG_DIR"
