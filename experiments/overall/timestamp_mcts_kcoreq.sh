#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LOG_DIR="$SCRIPT_DIR/log/timestamp_mcts_kcoreq"
TIMEOUT_SECONDS=5000
DATASETS=(stackoverflow reddit btc-stream bitcoin wikipedia)

PHC_BIN="${PHC_BIN:-$SCRIPT_DIR/../../baselines/kcore/MCTS-Project/phc}"

if [[ ! -f "$PHC_BIN" || ! -x "$PHC_BIN" ]]; then
    echo "[Error] PHC executable not found: $PHC_BIN" >&2
    exit 1
fi

PHC_BIN="$(realpath "$PHC_BIN")"

if [[ -z "${PHC_BIN:-}" || ! -x "$PHC_BIN" ]]; then
    echo "[Error] Cannot find PHC executable. Set PHC_BIN=/absolute/path/to/phc" >&2
    exit 1
fi
PHC_BIN="$(realpath "$PHC_BIN")"
DATASET_DIR="$(realpath "$DATASET_DIR")"
mkdir -p "$LOG_DIR"

run_phc() {
    local dataset="$1"
    local dataset_dir="$DATASET_DIR/$dataset"
    local input="$dataset_dir/timestamp.txt"
    local index="$dataset_dir/phc_file.txt"
    local log="$LOG_DIR/$dataset.log"
    local start elapsed rc

    if [[ ! -s "$input" ]]; then
        echo "[Skip] $dataset: missing or empty $input"
        return 0
    fi

    if [[ -s "$index" && -f "$log" ]] && grep -Fxq '[phc] status=SUCCESS' "$log"; then
        echo "[Skip] $dataset: PHC preprocessing already completed"
        return 0
    fi

    # Never mistake a partially written index for a completed one.
    rm -f "$index"

    {
        echo "=================================================="
        echo "[phc] dataset=$dataset"
        echo "[phc] input=$input"
        echo "[phc] index=$index"
        echo "[phc] start=$(date -Is)"
        echo "[phc] timeout_seconds=$TIMEOUT_SECONDS"
    } | tee -a "$log"

    start=$SECONDS
    # Author's PHC binary always writes ./phc_file.txt.
    # Execute from the dataset directory so indexes don't collide.
    if (cd "$dataset_dir" && timeout --signal=TERM --kill-after=30s "${TIMEOUT_SECONDS}s" "$PHC_BIN" "$input") >> "$log" 2>&1; then
        rc=0
    else
        rc=$?
    fi
    elapsed=$((SECONDS - start))

    if [[ "$rc" -eq 0 && -s "$index" ]]; then
        {
            echo "[phc] elapsed_seconds=$elapsed"
            echo "[phc] index_bytes=$(stat -c %s "$index")"
            echo '[phc] status=SUCCESS'
            echo "[phc] end=$(date -Is)"
        } | tee -a "$log"
    else
        rm -f "$index"
        if [[ "$rc" -eq 124 || "$rc" -eq 137 ]]; then
            status=TIMEOUT
        elif [[ "$rc" -eq 0 ]]; then
            status=MISSING_INDEX
        else
            status=FAILED
        fi
        {
            echo "[phc] elapsed_seconds=$elapsed"
            echo "[phc] exit_code=$rc"
            echo "[phc] status=$status"
            echo "[phc] end=$(date -Is)"
        } | tee -a "$log"
    fi
}

for dataset in "${DATASETS[@]}"; do
    run_phc "$dataset"
done

echo "[Done] PHC preprocessing pass finished. Logs: $LOG_DIR"
