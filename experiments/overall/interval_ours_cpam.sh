set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

BIN="../../build/benchmark/run"
LOG_DIR="./log/interval_ours_cpam"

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
        --rounds=1 \
        --warmup_rounds=0 \
        --bidirectional=true \
        --interval_container=cpam \
        --modes=static \
        > "$log_file" 2>&1


    local totals
    totals="$(awk '
        function get_value(prefix,    i, a) {
            for (i = 1; i <= NF; ++i) {
                if (index($i, prefix "=") == 1) {
                    split($i, a, "=")
                    return a[2] + 0
                }
            }
            return -1
        }

        function flush_query() {
            if (!in_query)
                return

            if (!have_extract) {
                print "ERROR: missing extract_s for a query" > "/dev/stderr"
                exit 2
            }
            if (!have_cc) {
                print "ERROR: missing static_cc avg_time_s for a query" > "/dev/stderr"
                exit 2
            }
            if (!have_kcore) {
                print "ERROR: missing static_kcore_hb avg_time_s for a query" > "/dev/stderr"
                exit 2
            }
            if (!have_bfs) {
                print "ERROR: missing static_bfs avg_time_s for a query" > "/dev/stderr"
                exit 2
            }

            cc_total += min_extract + cc_time
            kcore_total += min_extract + kcore_time
            bfs_total += min_extract + bfs_time
            extract_total += min_extract
            query_count++
        }

        /^========== Query [0-9]+\/[0-9]+/ {
            flush_query()

            in_query = 1
            have_extract = 0
            have_cc = 0
            have_kcore = 0
            have_bfs = 0

            min_extract = 0
            cc_time = 0
            kcore_time = 0
            bfs_time = 0

            next
        }

        in_query && /^\[extract\] / {
            x = get_value("extract_s")
            if (x >= 0) {
                if (!have_extract || x < min_extract) {
                    min_extract = x
                }
                have_extract = 1
            }
            next
        }

        in_query && /^\[static_cc\] avg_time_s=/ {
            x = get_value("avg_time_s")
            if (x >= 0) {
                cc_time = x
                have_cc = 1
            }
            next
        }

        in_query && /^\[static_kcore_hb\] avg_time_s=/ {
            x = get_value("avg_time_s")
            if (x >= 0) {
                kcore_time = x
                have_kcore = 1
            }
            next
        }

        in_query && /^\[static_bfs\] avg_time_s=/ {
            x = get_value("avg_time_s")
            if (x >= 0) {
                bfs_time = x
                have_bfs = 1
            }
            next
        }

        END {
            flush_query()

            printf "%.9f %.9f %.9f %.9f %d\n",
                   bfs_total,
                   cc_total,
                   kcore_total,
                   extract_total,
                   query_count
        }
    ' "$log_file")"

    local bfs_total cc_total kcore_total extract_total query_count
    read -r bfs_total cc_total kcore_total extract_total query_count <<< "$totals"
    bfs_total=$(awk -v x="$bfs_total" 'BEGIN {printf "%.9f", x * 10}')

    {
        echo
        echo "========== Total Query Time =========="
        echo "[total] queries=$query_count"
        echo "[total] warm_extract_s=$extract_total"
        echo "[total] bfs_s=$bfs_total"
        echo "[total] cc_s=$cc_total"
        echo "[total] kcore_s=$kcore_total"
        echo "======================================"
    } >> "$log_file"

    echo "[$idx/$total] Finished $name: BFS=$bfs_total s, CC=$cc_total s, KCore=$kcore_total s, warm_extract=$extract_total s"
}



#run_dataset 1 7  "flickr-growth"        "growth"
#sleep 10
#run_dataset 2 7  "youtube-growth"        "youtube"
#sleep 10
#run_dataset 3 7 "stackoverflow" "stackoverflow"
#sleep 10
#run_dataset 4 7 "reddit-reply"  "reddit"
#sleep 10
#run_dataset 5 7 "btc-stream"    "btc-stream"
#sleep 10
#run_dataset 6 7 "bitcoin"       "bitcoin"
#sleep 10
#run_dataset 7 7 "wikipedia"     "wikipedia"
sleep 10
run_dataset 6 7 "reference"       "reference"


echo "[Done] All datasets finished."