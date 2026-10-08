#!/usr/bin/env bash
set -euo pipefail

ulimit -s unlimited
: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="../../build/benchmark/run_scc"
LOG_DIR="./log/timestamp_ours_scc"

mkdir -p "$LOG_DIR"

aggregate_scc() {
    local log_file="$1"

    local scc_total
    scc_total=$(awk '
        /^\[temporal_scc\] avg_time_s=/ {
            split($2, a, "=")
            sum += a[2]
            count++
        }
        END {
            printf "%.9f", sum
        }
    ' "$log_file")

    local query_count
    query_count=$(awk '
        /^\[temporal_scc\] avg_time_s=/ {
            count++
        }
        END {
            print count + 0
        }
    ' "$log_file")

    {
        echo ""
        echo "========== Total Query Time =========="
        echo "[total] queries=$query_count"
        echo "[total] scc_s=$scc_total"
        echo "======================================"
    } >> "$log_file"

    echo "  SCC total: $scc_total s ($query_count queries)"
}

echo "[1/5] Running StackOverflow..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=stackoverflow \
    --input="$DATASET_DIR/stackoverflow/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/stackoverflow/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/stackoverflow.log" 2>&1

aggregate_scc "$LOG_DIR/stackoverflow.log"


echo "[2/5] Running Reddit-Reply..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=reddit-reply \
    --input="$DATASET_DIR/reddit/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/reddit/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/reddit-reply.log" 2>&1

aggregate_scc "$LOG_DIR/reddit-reply.log"


echo "[3/5] Running BTC-Stream..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=btc-stream \
    --input="$DATASET_DIR/btc-stream/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/btc-stream/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/btc-stream.log" 2>&1

aggregate_scc "$LOG_DIR/btc-stream.log"


echo "[4/5] Running Bitcoin..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=bitcoin \
    --input="$DATASET_DIR/bitcoin/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/bitcoin/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/bitcoin.log" 2>&1

aggregate_scc "$LOG_DIR/bitcoin.log"


echo "[5/5] Running Wikipedia..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=wikipedia \
    --input="$DATASET_DIR/wikipedia/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/wikipedia/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=false \
    --modes=temporal \
    > "$LOG_DIR/wikipedia.log" 2>&1

aggregate_scc "$LOG_DIR/wikipedia.log"


echo "[Done] All SCC datasets finished."