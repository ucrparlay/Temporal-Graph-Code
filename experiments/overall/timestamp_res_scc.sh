#!/bin/bash

set -e

ulimit -s unlimited
DATA_DIR=${DATASET_DIR}
LOG_DIR=./log/timestamp_res_scc

mkdir -p "$LOG_DIR"

echo "Running WindowSCC RES..."

graphs=(
   # "growth"
#   "youtube"
#    "stackoverflow"
#    "reddit"
#    "btc-stream"
#    "bitcoin"
    "wikipedia"
# "reference"
)

for graph in "${graphs[@]}"; do
    echo "========================================"
    echo "Running: $graph"
    echo "========================================"

    ./../../baselines/spannedSCC/main \
        "${DATA_DIR}/${graph}/timestamp.txt" \
        "${DATA_DIR}/${graph}/timestamp_query.txt" \
        "${DATA_DIR}/${graph}/output_RES.txt" \
        RES \
        > "${LOG_DIR}/${graph}.log" 2>&1

    echo "Finished: $graph"
done

echo "All done."