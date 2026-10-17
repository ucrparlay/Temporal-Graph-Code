#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BIN_CC="$SCRIPT_DIR/../../build/benchmark/run_cc"
BIN_SCC="$SCRIPT_DIR/../../build/benchmark/run_scc"

LOG_DIR="$SCRIPT_DIR/log/timestamp_ours_static"
TEMPORAL_CC_DIR="$SCRIPT_DIR/../overall/log/timestamp_ours_cc"
TEMPORAL_SCC_DIR="$SCRIPT_DIR/../overall/log/timestamp_ours_scc"

mkdir -p "$LOG_DIR/cc" "$LOG_DIR/scc"

declare -a CC_SUMMARY=()
declare -a SCC_SUMMARY=()

# Sum algorithm-only avg_time_s.
# Do not include extract_s, stats_s, or full_s.
sum_algorithm_time() {
    local log_file="$1"
    local tag="$2"
    local expected="$3"

    awk -v tag="$tag" -v expected="$expected" '
        {
            matched = ($1 == "[" tag "]")

            # Also accept [static_scc_xxx].
            if (tag == "static_scc" &&
                $1 ~ /^\[static_scc_[^]]+\]$/) {
                matched = 1
            }

            if (matched && $2 ~ /^avg_time_s=/) {
                split($2, a, "=")
                sum += a[2]
                count++
            }
        }
        END {
            if (count != expected) {
                printf "[Error] %s: found %d queries, expected %d\n", \
                    tag, count, expected > "/dev/stderr"
                exit 1
            }

            printf "%.9f", sum
        }
    ' "$log_file"
}

# Read temporal total time from the original log.
# Prefer [total] cc_s= / scc_s=.
# Fall back to summing temporal avg_time_s.
read_temporal_total() {
    local log_file="$1"
    local algo="$2"
    local expected="$3"

    awk -v algo="$algo" -v expected="$expected" '
        {
            tag = "[temporal_" algo "]"
            key = algo "_s"

            if ($1 == tag && $2 ~ /^avg_time_s=/) {
                split($2, a, "=")
                sum += a[2]
                count++
            }

            if ($1 == "[total]") {
                split($2, a, "=")
                if (a[1] == key) {
                    total = a[2]
                    found_total = 1
                }
            }
        }
        END {
            if (count != expected) {
                printf "[Error] Temporal %s: found %d queries, expected %d\n", \
                    algo, count, expected > "/dev/stderr"
                exit 1
            }

            if (found_total) {
                printf "%.9f", total
            } else {
                printf "%.9f", sum
            }
        }
    ' "$log_file"
}

run_case() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"
    local algo="$5"

    local bin
    local bidirectional
    local temporal_dir

    if [[ "$algo" == "cc" ]]; then
        bin="$BIN_CC"
        bidirectional=true
        temporal_dir="$TEMPORAL_CC_DIR"
    else
        bin="$BIN_SCC"
        bidirectional=false
        temporal_dir="$TEMPORAL_SCC_DIR"
    fi

    local graph_file="$DATASET_DIR/$dir/timestamp.bin"
    local query_file="$DATASET_DIR/$dir/timestamp_query.txt"

    local log_file="$LOG_DIR/$algo/$name.log"
    local temporal_log="$temporal_dir/$name.log"

    echo "[$idx/$total] Running $name ($algo)..."

    for file in "$bin" "$graph_file" "$query_file" "$temporal_log"; do
        if [[ ! -f "$file" ]]; then
            echo "[Error] Missing file: $file" >&2
            exit 1
        fi
    done

    if [[ ! -x "$bin" ]]; then
        echo "[Error] Not executable: $bin" >&2
        exit 1
    fi

    local num_queries
    num_queries="$(awk '
        NF && $1 !~ /^#/ { count++ }
        END { print count + 0 }
    ' "$query_file")"

    # Run Static CC / SCC.
    "$bin" \
        --graph_type=timestamp \
        --graph_name="$name" \
        --input="$graph_file" \
        --format=bin \
        --query_file="$query_file" \
        --rounds=3 \
        --warmup_rounds=1 \
        --bidirectional="$bidirectional" \
        --modes=static \
        > "$log_file" 2>&1

    # Static algorithm-only time.
    local static_total
    static_total="$(sum_algorithm_time \
        "$log_file" "static_$algo" "$num_queries")"

    # Existing temporal algorithm time.
    local temporal_total
    temporal_total="$(read_temporal_total \
        "$temporal_log" "$algo" "$num_queries")"

    # Temporal / Static.
    local ratio
    ratio="$(awk \
        -v t="$temporal_total" \
        -v s="$static_total" '
        BEGIN {
            if (s <= 0) {
                print "[Error] Static time must be positive" > "/dev/stderr"
                exit 1
            }
            printf "%.6f", t / s
        }
    ')"

    # Append results to the static log.
    {
        echo
        echo "========== Temporal vs Static =========="
        echo "[total] queries=$num_queries"
        echo "[temporal] ${algo}_s=$temporal_total"
        echo "[static_algorithm_only] ${algo}_s=$static_total"
        echo "[ratio] ${algo}=$ratio"
        echo "========================================"
    } >> "$log_file"

    local summary
    printf -v summary "%-18s %14.6f %14.6f %12.4fx" \
        "$name" "$temporal_total" "$static_total" "$ratio"

    if [[ "$algo" == "cc" ]]; then
        CC_SUMMARY+=("$summary")
    else
        SCC_SUMMARY+=("$summary")
    fi

    echo "[$idx/$total] Finished $name ($algo): Temporal=${temporal_total}s Static=${static_total}s Ratio=${ratio}x"
}

run_dataset() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"

    run_case "$idx" "$total" "$name" "$dir" "cc"
    run_case "$idx" "$total" "$name" "$dir" "scc"
}

run_dataset 1 5 "stackoverflow" "stackoverflow"
run_dataset 2 5 "reddit-reply"  "reddit"
run_dataset 3 5 "btc-stream"    "btc-stream"
run_dataset 4 5 "bitcoin"       "bitcoin"
run_dataset 5 5 "wikipedia"     "wikipedia"

echo
echo "================ Timestamp CC: Temporal / Static ================"
printf "%-18s %14s %14s %13s\n" \
    "Dataset" "Temporal(s)" "Static(s)" "Speedup"
echo "-----------------------------------------------------------------"

for line in "${CC_SUMMARY[@]}"; do
    echo "$line"
done

echo
echo "================ Timestamp SCC: Temporal / Static ================"
printf "%-18s %14s %14s %13s\n" \
    "Dataset" "Temporal(s)" "Static(s)" "Speedup"
echo "------------------------------------------------------------------"

for line in "${SCC_SUMMARY[@]}"; do
    echo "$line"
done

echo "=================================================================="
echo "[Done] All datasets finished."
