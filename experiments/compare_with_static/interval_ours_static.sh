
#!/usr/bin/env bash
set -euo pipefail

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BIN="$SCRIPT_DIR/../../build/benchmark/run"
LOG_DIR="$SCRIPT_DIR/log/interval_ours_static"
TEMPORAL_LOG_DIR="$SCRIPT_DIR/../overall/log/interval_ours"

mkdir -p "$LOG_DIR"

declare -a SUMMARY_LINES=()

run_dataset() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"

    local graph_file="$DATASET_DIR/$dir/interval.bin"
    local query_file="$DATASET_DIR/$dir/interval_query.txt"
    local sources_file="$DATASET_DIR/$dir/sources.txt"

    local log_file="$LOG_DIR/$name.log"
    local temporal_log="$TEMPORAL_LOG_DIR/$name.log"

    echo "[$idx/$total] Running $name..."

    for file in "$graph_file" "$query_file" "$sources_file" "$temporal_log"; do
        if [[ ! -f "$file" ]]; then
            echo "[Error] Missing file: $file" >&2
            exit 1
        fi
    done

    local queries
    queries="$(paste -sd, "$query_file")"

    local num_queries
    num_queries="$(awk 'NF {n++} END {print n+0}' "$query_file")"

    # Run static algorithms.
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
        --modes=static \
        > "$log_file" 2>&1

    # Static algorithm time ONLY (excluding extract).
    local static_sums
    static_sums="$(awk -v expected="$num_queries" '
        /^\[static_bfs\] avg_time_s=/ {
            split($2, a, "=")
            bfs += a[2]
            nb++
        }
        /^\[static_cc\] avg_time_s=/ {
            split($2, a, "=")
            cc += a[2]
            nc++
        }
        /^\[static_kcore_hb\] avg_time_s=/ {
            split($2, a, "=")
            kcore += a[2]
            nk++
        }
        END {
            if (nb != expected || nc != expected || nk != expected) {
                printf "[Error] Static counts: BFS=%d CC=%d KCore=%d expected=%d\n", \
                    nb, nc, nk, expected > "/dev/stderr"
                exit 1
            }
            printf "%.9f %.9f %.9f\n", bfs * 10, cc, kcore
        }
    ' "$log_file")"

    local static_bfs static_cc static_kcore
    read -r static_bfs static_cc static_kcore <<< "$static_sums"

    # Read existing temporal times.
    local temporal_sums
    temporal_sums="$(awk -v expected="$num_queries" '
        /^\[total\] bfs_s=/ {
            split($2, a, "=")
            total_bfs = a[2]
        }
        /^\[total\] cc_s=/ {
            split($2, a, "=")
            total_cc = a[2]
        }
        /^\[total\] kcore_s=/ {
            split($2, a, "=")
            total_kcore = a[2]
        }

        /^\[temporal_bfs\] avg_time_s=/ {
            split($2, a, "=")
            bfs += a[2]
            nb++
        }
        /^\[temporal_cc\] avg_time_s=/ {
            split($2, a, "=")
            cc += a[2]
            nc++
        }
        /^\[temporal_kcore_hb\] avg_time_s=/ {
            split($2, a, "=")
            kcore += a[2]
            nk++
        }

        END {
            if (total_bfs != "" && total_cc != "" && total_kcore != "") {
                printf "%.9f %.9f %.9f\n", \
                    total_bfs, total_cc, total_kcore
            } else {
                if (nb != expected || nc != expected || nk != expected) {
                    print "[Error] Temporal query count mismatch" > "/dev/stderr"
                    exit 1
                }
                printf "%.9f %.9f %.9f\n", bfs * 10, cc, kcore
            }
        }
    ' "$temporal_log")"

    local temporal_bfs temporal_cc temporal_kcore
    read -r temporal_bfs temporal_cc temporal_kcore <<< "$temporal_sums"

    # Ratio = Temporal / Static.
    local ratios
    ratios="$(awk \
        -v tb="$temporal_bfs" -v sb="$static_bfs" \
        -v tc="$temporal_cc" -v sc="$static_cc" \
        -v tk="$temporal_kcore" -v sk="$static_kcore" '
        BEGIN {
            if (sb <= 0 || sc <= 0 || sk <= 0) {
                print "[Error] Invalid static time" > "/dev/stderr"
                exit 1
            }
            printf "%.6f %.6f %.6f\n", tb/sb, tc/sc, tk/sk
        }
    ')"

    local bfs_ratio cc_ratio kcore_ratio
    read -r bfs_ratio cc_ratio kcore_ratio <<< "$ratios"

    {
        echo
        echo "========== Temporal vs Static =========="
        echo "[temporal] bfs_s=$temporal_bfs"
        echo "[temporal] cc_s=$temporal_cc"
        echo "[temporal] kcore_s=$temporal_kcore"
        echo "[static_algorithm_only] bfs_s=$static_bfs"
        echo "[static_algorithm_only] cc_s=$static_cc"
        echo "[static_algorithm_only] kcore_s=$static_kcore"
        echo "[ratio] bfs=$bfs_ratio"
        echo "[ratio] cc=$cc_ratio"
        echo "[ratio] kcore=$kcore_ratio"
        echo "========================================"
    } >> "$log_file"

    printf -v summary "%-18s %12.4fx %12.4fx %12.4fx" \
        "$name" "$bfs_ratio" "$cc_ratio" "$kcore_ratio"

    SUMMARY_LINES+=("$summary")

    echo "[$idx/$total] Finished $name: BFS=${bfs_ratio}x CC=${cc_ratio}x KCore=${kcore_ratio}x"
}

#run_dataset 1 8  "flickr-growth"        "growth"
#run_dataset 2 8  "youtube-growth"        "youtube"
#run_dataset 3 8 "stackoverflow" "stackoverflow"
run_dataset 4 8 "reddit-reply"  "reddit"
#run_dataset 5 8 "btc-stream"   "btc-stream"
#run_dataset 6 8 "bitcoin"      "bitcoin"
#run_dataset 7 8 "wikipedia"    "wikipedia"
run_dataset 8 8 "reference"    "reference"

echo
echo "================ Temporal / Static ================"
printf "%-18s %13s %13s %13s\n" \
    "Dataset" "BFS" "CC" "KCore"
echo "---------------------------------------------------"

for line in "${SUMMARY_LINES[@]}"; do
    echo "$line"
done

echo "==================================================="
echo "[Done] All datasets finished."
