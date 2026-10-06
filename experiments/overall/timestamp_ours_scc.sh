#!/usr/bin/env bash
set -euo pipefail

ulimit -s unlimited
: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="../../build/benchmark/run_scc"
LOG_DIR="./log/timestamp_ours_scc"

mkdir -p "$LOG_DIR"

echo "[1/5] Running StackOverflow..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=stackoverflow \
    --input="$DATASET_DIR/stackoverflow/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/stackoverflow/timestamp_query.txt" \
    --rounds=1 \
    --warmup_rounds=0 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/stackoverflow.log" 2>&1

echo "[2/5] Running Reddit-Reply..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=reddit-reply \
    --input="$DATASET_DIR/reddit/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/reddit/timestamp_query.txt" \
    --rounds=1 \
    --warmup_rounds=0 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/reddit-reply.log" 2>&1

echo "[3/5] Running BTC-Stream..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=btc-stream \
    --input="$DATASET_DIR/btc-stream/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/btc-stream/timestamp_query.txt" \
    --rounds=1 \
    --warmup_rounds=0 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/btc-stream.log" 2>&1

echo "[4/5] Running Bitcoin..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=bitcoin \
    --input="$DATASET_DIR/bitcoin/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/bitcoin/timestamp_query.txt" \
    --rounds=1 \
    --warmup_rounds=0 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/bitcoin.log" 2>&1

echo "[5/5] Running Wikipedia..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=wikipedia \
    --input="$DATASET_DIR/wikipedia/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/wikipedia/timestamp_query.txt" \
    --rounds=1 \
    --warmup_rounds=0 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/wikipedia.log" 2>&1

echo "[Done] All SCC datasets finished."