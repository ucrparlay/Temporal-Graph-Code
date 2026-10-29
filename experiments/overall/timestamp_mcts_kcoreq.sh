#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LOG_DIR="$SCRIPT_DIR/log/timestamp_mcts_kcoreq"
TIMEOUT_SECONDS="${TIMEOUT_SECONDS:-5000}"
DATASETS=(
    #growth 
#youtube stackoverflow reddit btc-stream bitcoin wikipedia
reference)

MCTS_DIR="$SCRIPT_DIR/../../baselines/kcore/MCTS-Project"
PHC_BIN="${PHC_BIN:-$MCTS_DIR/phc}"
MCTS_BIN="${MCTS_BIN:-$MCTS_DIR/mcts_kcoreq}"
MCTS_SRC="${MCTS_SRC:-$MCTS_DIR/Code/mcts_kcoreq.cpp}"

if [[ ! -f "$PHC_BIN" || ! -x "$PHC_BIN" ]]; then
    echo "[Error] PHC executable not found or not executable: $PHC_BIN" >&2
    exit 1
fi
PHC_BIN="$(realpath "$PHC_BIN")"
DATASET_DIR="$(realpath "$DATASET_DIR")"
mkdir -p "$LOG_DIR"

# Build the custom MCTS query executable, not the author's original mcts binary.
# If an existing executable is supplied without its source, use it as-is.
if [[ ! -x "$MCTS_BIN" ]] || { [[ -f "$MCTS_SRC" ]] && [[ "$MCTS_SRC" -nt "$MCTS_BIN" ]]; }; then
    if [[ ! -f "$MCTS_SRC" ]]; then
        echo "[Error] Custom MCTS source missing: $MCTS_SRC" >&2
        echo "        Put mcts_kcoreq.cpp there, or set MCTS_BIN to a compiled executable." >&2
        exit 1
    fi
    echo "[Build] Compiling $MCTS_SRC -> $MCTS_BIN"
    g++ -O3 -std=c++17 "$MCTS_SRC" -o "$MCTS_BIN"
fi
if [[ ! -x "$MCTS_BIN" ]]; then
    echo "[Error] Custom MCTS executable missing: $MCTS_BIN" >&2
    exit 1
fi
MCTS_BIN="$(realpath "$MCTS_BIN")"

audit() {
    local log="$1"; shift
    printf '%s\n' "$*" | tee -a "$log"
}

run_dataset() {
    local dataset="$1"
    local dataset_dir="$DATASET_DIR/$dataset"
    local input="$dataset_dir/timestamp.txt"
    local index="$dataset_dir/phc_file.txt"
    local windows="$dataset_dir/timestamp_query.txt"
    local ks="$dataset_dir/kcore_k.txt"
    local log="$LOG_DIR/$dataset.log"
    local start elapsed rc status run_log

    if [[ ! -s "$input" ]]; then
        echo "[Skip] $dataset: missing or empty $input"
        return 0
    fi

    # A completed PHC stage requires both a nonempty index and its log marker.
    if [[ -s "$index" && -f "$log" ]] && grep -Fxq '[phc] status=SUCCESS' "$log"; then
        echo "[Skip] $dataset: PHC already completed"
    else
        # Start a fresh log to invalidate any older MCTS success marker when PHC is rebuilt.
        : > "$log"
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
        # PHC writes ./phc_file.txt, so run it inside this dataset directory.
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
            status=FAILED
            if [[ "$rc" -eq 124 ]]; then status=TIMEOUT;
            elif [[ "$rc" -eq 137 ]]; then status=KILLED_OR_TIMEOUT;
            elif [[ "$rc" -eq 0 ]]; then status=MISSING_INDEX; fi
            {
                echo "[phc] elapsed_seconds=$elapsed"
                echo "[phc] exit_code=$rc"
                echo "[phc] status=$status"
                echo "[phc] end=$(date -Is)"
            } | tee -a "$log"
            echo "[Skip] $dataset: PHC unsuccessful; MCTS queries not run"
            return 0
        fi
    fi

    if [[ ! -s "$windows" || ! -s "$ks" ]]; then
        audit "$log" "[mcts] status=SKIPPED_MISSING_QUERY_INPUT windows=$windows ks=$ks"
        return 0
    fi

    # Only skip if the current PHC index exists AND the query phase succeeded.
    if grep -Fxq '[mcts] status=SUCCESS' "$log" && grep -q '^\[mcts_index\] mode=FULL ' "$log"; then
        echo "[Skip] $dataset: MCTS queries already completed"
        return 0
    fi

    {
        echo "=================================================="
        echo "[mcts] dataset=$dataset"
        echo "[mcts] executable=$MCTS_BIN"
        echo "[mcts] windows=$windows"
        echo "[mcts] ks=$ks"
        echo "[mcts] start=$(date -Is)"
        echo "[mcts] timeout_seconds=$TIMEOUT_SECONDS"
    } | tee -a "$log"

    run_log="$(mktemp "$LOG_DIR/.${dataset}.mcts.XXXXXX")"
    start=$SECONDS
    if timeout --signal=TERM --kill-after=30s "${TIMEOUT_SECONDS}s" \
        "$MCTS_BIN" "$input" "$index" "$windows" "$ks" > "$run_log" 2>&1; then
        rc=0
    else
        rc=$?
    fi
    elapsed=$((SECONDS - start))
    cat "$run_log" >> "$log"

    # Check only this run, never summaries left by an earlier failed attempt.
    if [[ "$rc" -eq 0 ]] && grep -q '^\[query_summary\] queries=' "$run_log" && \
        grep -q '^\[preprocess_summary\]' "$run_log" && \
        grep -q '^\[mcts_index\] mode=FULL ' "$run_log"; then
        {
            echo "[mcts] elapsed_seconds=$elapsed"
            echo '[mcts] status=SUCCESS'
            echo "[mcts] end=$(date -Is)"
        } | tee -a "$log"
    else
        status=FAILED
        if [[ "$rc" -eq 124 ]]; then status=TIMEOUT;
        elif [[ "$rc" -eq 137 ]]; then status=KILLED_OR_TIMEOUT;
        elif [[ "$rc" -eq 0 ]]; then status=MISSING_SUMMARY; fi
        {
            echo "[mcts] elapsed_seconds=$elapsed"
            echo "[mcts] exit_code=$rc"
            echo "[mcts] status=$status"
            echo "[mcts] end=$(date -Is)"
        } | tee -a "$log"
    fi
    rm -f "$run_log"
}

for dataset in "${DATASETS[@]}"; do
    run_dataset "$dataset"
done

echo "[Done] PHC + MCTS benchmark pass finished. Logs: $LOG_DIR"
