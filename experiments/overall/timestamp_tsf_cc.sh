#!/bin/bash

set -e

DATA_DIR=${DATASET_DIR}
LOG_DIR=./log/timestamp_tsf_cc

mkdir -p "$LOG_DIR"


echo "Running WindowCC TSF..."

graphs=(
#    "growth"
#"youtube"
#    "stackoverflow"
#    "reddit"
 #   "btc-stream"
  #  "bitcoin"
   # "wikipedia"
   "reference"
)

for graph in "${graphs[@]}"; do
    echo "========================================"
    echo "Running: $graph"
    echo "========================================"

    ./../../baselines/spannedCC/main \
        "${DATA_DIR}/${graph}/timestamp.txt" \
        "${DATA_DIR}/${graph}/timestamp_query.txt" \
        "${DATA_DIR}/${graph}/output_TSF-MSF.txt" \
        TSF-MSF \
        > "${LOG_DIR}/${graph}.log" 2>&1

    echo "Finished: $graph"
done

echo "All done."