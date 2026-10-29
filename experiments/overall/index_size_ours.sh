#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="${BIN:-../../build/benchmark/index_size}"
LOG_DIR="./log/index_size_ours"

mkdir -p "$LOG_DIR"

# All datasets
DATASETS=(
    "flickr-growth:growth"
#    "youtube-growth:youtube"
#    "stackoverflow:stackoverflow"
#    "reddit-reply:reddit"
    "btc-stream:btc-stream"
    "bitcoin:bitcoin"
    "wikipedia:wikipedia"
 #   "reference:reference"
)

# Three containers
CONTAINERS=(
    "timestamp:csr"
    "interval:interval_tree"
    "interval:cpam"
)

TOTAL=$((${#DATASETS[@]} * ${#CONTAINERS[@]}))
CURRENT=0
FAILED=0

SUMMARY="$LOG_DIR/summary.tsv"

printf "dataset\tgraph_type\tcontainer\tindex_bytes\tindex_gib\tstatus\n" \
    > "$SUMMARY"

if [[ ! -x "$BIN" ]]; then
    echo "[ERROR] Executable not found: $BIN" >&2
    exit 1
fi

run_dataset() {
    local name="$1"
    local dir="$2"
    local graph_type="$3"
    local container="$4"

    CURRENT=$((CURRENT + 1))

    local graph_file="$DATASET_DIR/$dir/${graph_type}.bin"
    local output_dir="$LOG_DIR/${graph_type}_${container}"
    local log_file="$output_dir/$name.log"

    mkdir -p "$output_dir"

    echo "[$CURRENT/$TOTAL] Running $name ($graph_type, $container)..."

    if [[ ! -f "$graph_file" ]]; then
        echo "[ERROR] Missing graph file: $graph_file" > "$log_file"

        printf "%s\t%s\t%s\tNA\tNA\tMISSING\n" \
            "$name" "$graph_type" "$container" >> "$SUMMARY"

        FAILED=$((FAILED + 1))
        echo "[$CURRENT/$TOTAL] MISSING: $graph_file"
        return 0
    fi

    local -a args=(
        --graph_type="$graph_type"
        --graph_name="$name"
        --input="$graph_file"
        --format=bin
        --bidirectional=true
    )

    if [[ "$graph_type" == "interval" ]]; then
        args+=(--interval_container="$container")
    fi

    local rc=0

    "$BIN" "${args[@]}" > "$log_file" 2>&1 || rc=$?

    if [[ "$rc" -ne 0 ]]; then
        printf "%s\t%s\t%s\tNA\tNA\tFAILED(%s)\n" \
            "$name" "$graph_type" "$container" "$rc" >> "$SUMMARY"

        FAILED=$((FAILED + 1))
        echo "[$CURRENT/$TOTAL] FAILED $name ($container), exit=$rc"
        return 0
    fi

    # Parse [index_size] output
    local index_bytes
    local index_gib

    index_bytes="$(awk '
        /^\[index_size\]/ {
            for (i = 1; i <= NF; i++) {
                if ($i ~ /^index_bytes=/) {
                    split($i, a, "=")
                    print a[2]
                    exit
                }
            }
        }
    ' "$log_file")"

    index_gib="$(awk '
        /^\[index_size\]/ {
            for (i = 1; i <= NF; i++) {
                if ($i ~ /^index_gib=/) {
                    split($i, a, "=")
                    print a[2]
                    exit
                }
            }
        }
    ' "$log_file")"

    if [[ -z "$index_bytes" || -z "$index_gib" ]]; then
        printf "%s\t%s\t%s\tNA\tNA\tNO_RESULT\n" \
            "$name" "$graph_type" "$container" >> "$SUMMARY"

        FAILED=$((FAILED + 1))
        echo "[$CURRENT/$TOTAL] NO_RESULT: $name ($container)"
        return 0
    fi

    printf "%s\t%s\t%s\t%s\t%s\tSUCCESS\n" \
        "$name" "$graph_type" "$container" \
        "$index_bytes" "$index_gib" >> "$SUMMARY"

    echo "[$CURRENT/$TOTAL] Finished $name ($container): ${index_gib} GiB"
}

echo "=========================================="
echo "Index Size Benchmark"
echo "Datasets: ${#DATASETS[@]}"
echo "Containers: ${#CONTAINERS[@]}"
echo "Total runs: $TOTAL"
echo "Binary: $BIN"
echo "Log directory: $LOG_DIR"
echo "=========================================="

for dataset in "${DATASETS[@]}"; do
    IFS=: read -r name dir <<< "$dataset"

    for entry in "${CONTAINERS[@]}"; do
        IFS=: read -r graph_type container <<< "$entry"

        run_dataset "$name" "$dir" "$graph_type" "$container"
    done
done

echo
echo "========== Index Size Summary =========="
column -t -s $'\t' "$SUMMARY" || cat "$SUMMARY"
echo "========================================"
echo "Total runs: $TOTAL"
echo "Failed runs: $FAILED"
echo "Summary: $SUMMARY"
echo "[Done] All datasets processed."

if (( FAILED > 0 )); then
    exit 1
fi
