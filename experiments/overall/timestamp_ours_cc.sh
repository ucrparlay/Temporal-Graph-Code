#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="../../build/benchmark/run_cc"
LOG_DIR="./log/timestamp_ours_cc"

mkdir -p "$LOG_DIR"

aggregate_cc() {
    local log_file="$1"

    local cc_total
    cc_total=$(awk '
        /^\[temporal_cc\] avg_time_s=/ {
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
        /^\[temporal_cc\] avg_time_s=/ {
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
        echo "[total] cc_s=$cc_total"
        echo "======================================"
    } >> "$log_file"

    echo "  CC total: $cc_total s ($query_count queries)"
}


echo "[1/8] Running flickr-growth..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=flickr-growth \
    --input="$DATASET_DIR/growth/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/growth/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/flickr-growth.log" 2>&1
aggregate_cc "$LOG_DIR/flickr-growth.log"


echo "[2/8] Running youtube-growth..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=youtube-growth \
    --input="$DATASET_DIR/youtube/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/youtube/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/youtube.log" 2>&1
aggregate_cc "$LOG_DIR/youtube.log"

echo "[3/8] Running StackOverflow..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=stackoverflow \
    --input="$DATASET_DIR/stackoverflow/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/stackoverflow/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/stackoverflow.log" 2>&1

aggregate_cc "$LOG_DIR/stackoverflow.log"


echo "[4/8] Running Reddit-Reply..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=reddit-reply \
    --input="$DATASET_DIR/reddit/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/reddit/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/reddit-reply.log" 2>&1

aggregate_cc "$LOG_DIR/reddit-reply.log"


echo "[5/8] Running BTC-Stream..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=btc-stream \
    --input="$DATASET_DIR/btc-stream/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/btc-stream/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/btc-stream.log" 2>&1

aggregate_cc "$LOG_DIR/btc-stream.log"


echo "[6/8] Running Bitcoin..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=bitcoin \
    --input="$DATASET_DIR/bitcoin/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/bitcoin/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/bitcoin.log" 2>&1

aggregate_cc "$LOG_DIR/bitcoin.log"


echo "[7/8] Running Wikipedia..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=wikipedia \
    --input="$DATASET_DIR/wikipedia/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/wikipedia/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/wikipedia.log" 2>&1

aggregate_cc "$LOG_DIR/wikipedia.log"

echo "[8/8] Running Reference..."
"$BIN" \
    --graph_type=timestamp \
    --graph_name=reference \
    --input="$DATASET_DIR/reference/timestamp.bin" \
    --format=bin \
    --query_file="$DATASET_DIR/reference/timestamp_query.txt" \
    --rounds=3 \
    --warmup_rounds=1 \
    --bidirectional=true \
    --modes=temporal \
    > "$LOG_DIR/reference.log" 2>&1

aggregate_cc "$LOG_DIR/reference.log"

echo "[Done] All datasets finished."