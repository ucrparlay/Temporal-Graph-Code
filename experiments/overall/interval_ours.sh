set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="../../build/benchmark/run"
LOG_DIR="./log/interval_ours"

mkdir -p "$LOG_DIR"

run_dataset() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"

    local graph_file="$DATASET_DIR/$dir/interval.bin"
    local query_file="$DATASET_DIR/$dir/interval_query.txt"
    local sources_file="$DATASET_DIR/$dir/sources.txt"
    local log_file="$LOG_DIR/$name.log"

    echo "[$idx/$total] Running $name..."

    # Convert:
    #   10
    #   20
    #   30
    # to:
    #   10,20,30
    local queries
    queries="$(paste -sd, "$query_file")"

    "$BIN" \
        --graph_type=interval \
        --graph_name="$name" \
        --input="$graph_file" \
        --format=bin \
        --ts_start_seq="$queries" \
        --ts_end_seq="$queries" \
        --sources_file="$sources_file" \
        --num_sources=10 \
        --rounds=3 \
        --warmup_rounds=1 \
        --bidirectional=true \
        --interval_container=interval_tree \
        > "$log_file" 2>&1

    # Sum avg_time_s over all queries and append to the log.
    local bfs_total cc_total kcore_total

    bfs_total="$(awk '
        /^\[temporal_bfs\] avg_time_s=/ {
            split($2, a, "=")
            sum += a[2]
        }
        END { printf "%.9f", sum }
    ' "$log_file")"
    bfs_total=$(awk -v x="$bfs_total" 'BEGIN {printf "%.9f", x * 10}')

    cc_total="$(awk '
        /^\[temporal_cc\] avg_time_s=/ {
            split($2, a, "=")
            sum += a[2]
        }
        END { printf "%.9f", sum }
    ' "$log_file")"

    kcore_total="$(awk '
        /^\[temporal_kcore_hb\] avg_time_s=/ {
            split($2, a, "=")
            sum += a[2]
        }
        END { printf "%.9f", sum }
    ' "$log_file")"

    {
        echo
        echo "========== Total Query Time =========="
        echo "[total] bfs_s=$bfs_total"
        echo "[total] cc_s=$cc_total"
        echo "[total] kcore_s=$kcore_total"
        echo "======================================"
    } >> "$log_file"

    echo "[$idx/$total] Finished $name: BFS=$bfs_total s, CC=$cc_total s, KCore=$kcore_total s"
}

#run_dataset 1 8  "flickr-growth"        "growth"
#run_dataset 2 8  "youtube-growth"        "youtube"
#run_dataset 3 8 "stackoverflow" "stackoverflow"
run_dataset 4 8 "reddit-reply"  "reddit"
#run_dataset 5 8 "btc-stream"    "btc-stream"
#run_dataset 6 8 "bitcoin"       "bitcoin"
#run_dataset 7 8 "wikipedia"     "wikipedia"
run_dataset 8 8 "reference"     "reference"

echo "[Done] All datasets finished."