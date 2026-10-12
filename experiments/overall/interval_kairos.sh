#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

export LD_LIBRARY_PATH="$HOME/miniconda3/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BIN_DIR="$SCRIPT_DIR/../../baselines/kairos/tgdb/build/apps"
LOG_DIR="$SCRIPT_DIR/log/interval_kairos"

NUM_SOURCES=10
EXPECTED_ROUNDS=3

mkdir -p "$LOG_DIR"

# Check executables.
for app in bfs_cover cc_cover kcore_cover; do
    if [[ ! -x "$BIN_DIR/$app" ]]; then
        echo "[Error] Executable not found: $BIN_DIR/$app" >&2
        exit 1
    fi
done

run_app() {
    local app="$1"
    local graph="$2"
    local sources="$3"
    local query_file="$4"
    local log_file="$5"

    local total="0"
    local qidx=0
    local ts avg output

    echo "========== $app ==========" >> "$log_file"

    while IFS= read -r ts || [[ -n "$ts" ]]; do
        ts="${ts%$'\r'}"
        [[ -z "${ts//[[:space:]]/}" ]] && continue
        [[ "$ts" =~ ^[[:space:]]*# ]] && continue

        if [[ ! "$ts" =~ ^-?[0-9]+$ ]]; then
            echo "[Error] Invalid timestamp: $ts" >&2
            exit 1
        fi

        qidx=$((qidx + 1))

        echo "[$app] Query $qidx: [$ts, $ts]" >&2

        # Kairos internally performs warmup + 3 measured rounds.
        if [[ "$app" == "bfs_cover" ]]; then
            output=$("$BIN_DIR/$app" \
                "$graph" "$sources" "$ts" "$ts" 2>&1)
        else
            output=$("$BIN_DIR/$app" \
                "$graph" "$ts" "$ts" 2>&1)
        fi

        {
            echo
            echo "---------- Query $qidx [$ts,$ts] ----------"
            printf '%s\n' "$output"
        } >> "$log_file"

        # Average 3 measured runtimes.
        # BFS runtime includes all 10 sources: do not divide by 10.
        avg=$(printf '%s\n' "$output" | awk \
            -v expected="$EXPECTED_ROUNDS" '
            /^runtime[[:space:]]*:[[:space:]]*PBBS-time:/ {
                sum += $NF
                n++
            }
            END {
                if (n != expected) {
                    printf "[Error] Expected %d rounds, got %d\n",
                           expected, n > "/dev/stderr"
                    exit 1
                }
                printf "%.9f", sum / n
            }
        ')

        echo "[$app] avg_time_s=$avg" >> "$log_file"

        # Sum query averages; do not divide by query count.
        total=$(awk -v a="$total" -v b="$avg" '
            BEGIN { printf "%.9f", a+b }
        ')

    done < "$query_file"

    if (( qidx == 0 )); then
        echo "[Error] No queries in $query_file" >&2
        exit 1
    fi

    echo "[$app] queries=$qidx" >> "$log_file"
    echo "[$app] total_time_s=$total" >> "$log_file"

    printf '%s' "$total"
}

run_dataset() {
    local idx="$1"
    local count="$2"
    local name="$3"
    local dir="$4"

    local dataset_path="$DATASET_DIR/$dir"

    local graph_file="$dataset_path/interval.txt.snap.ligra.symmetric"
    local query_file="$dataset_path/interval_query.txt"
    local sources_file="$dataset_path/sources.txt"
    local log_file="$LOG_DIR/$name.log"

    echo "[$idx/$count] Running $name..."

    for file in "$graph_file" "$query_file" "$sources_file"; do
        if [[ ! -f "$file" ]]; then
            echo "[Error] File not found: $file" >&2
            exit 1
        fi
    done

    # Convert 10 source IDs into comma-separated format.
    local sources
    sources=$(head -n "$NUM_SOURCES" "$sources_file" \
        | tr -d '\r' \
        | paste -sd, -)

    local actual_sources
    actual_sources=$(awk -F, '{print NF}' <<< "$sources")

    if (( actual_sources != NUM_SOURCES )); then
        echo "[Error] Expected $NUM_SOURCES sources, got $actual_sources" >&2
        exit 1
    fi

    {
        echo "========== Kairos Benchmark =========="
        echo "Dataset: $name"
        echo "Graph: $graph_file"
        echo "Query file: $query_file"
        echo "Sources: $sources"
        echo "Rounds: $EXPECTED_ROUNDS"
        echo "Timing: PBBS runtime only"
        echo "======================================"
    } > "$log_file"

    local bfs_total cc_total kcore_total

    bfs_total=$(run_app \
        "bfs_cover" "$graph_file" "$sources" \
        "$query_file" "$log_file")

    cc_total=$(run_app \
        "cc_cover" "$graph_file" "$sources" \
        "$query_file" "$log_file")

    kcore_total=$(run_app \
        "kcore_cover" "$graph_file" "$sources" \
        "$query_file" "$log_file")

    {
        echo
        echo "========== Total Query Time =========="
        echo "[total] bfs_s=$bfs_total"
        echo "[total] cc_s=$cc_total"
        echo "[total] kcore_s=$kcore_total"
        echo "======================================"
    } >> "$log_file"

    echo "[$idx/$count] Finished $name: BFS=$bfs_total s, CC=$cc_total s, KCore=$kcore_total s"
}

run_dataset 1 5 "stackoverflow" "stackoverflow"
run_dataset 2 5 "reddit-reply"  "reddit"
run_dataset 3 5 "btc-stream"    "btc-stream"
run_dataset 4 5 "bitcoin"       "bitcoin"
run_dataset 5 5 "wikipedia"     "wikipedia"

echo "[Done] All datasets finished."