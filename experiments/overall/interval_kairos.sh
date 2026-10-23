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

for app in bfs_cover cc_cover kcore_cover; do
    if [[ ! -x "$BIN_DIR/$app" ]]; then
        echo "[Error] Executable not found: $BIN_DIR/$app" >&2
        exit 1
    fi
done

get_cached_avg() {
    local app="$1" qidx="$2" ts="$3" log_file="$4"

    awk -v app="$app" -v idx="$qidx" -v ts="$ts" '
        BEGIN {
            section = "========== " app " =========="
            query_prefix = "---------- Query " idx " ["
            wanted = "---------- Query " idx " [" ts "," ts "] ----------"
            avg_prefix = "[" app "] avg_time_s="
        }
        /^========== .* ==========$/ {
            in_section = ($0 == section)
            matching = 0
            next
        }
        in_section && index($0, "---------- Query ") == 1 {
            matching = ($0 == wanted)
            if (index($0, query_prefix) == 1 && !matching) {
                printf "[Error] Query %d timestamp changed in existing log. " \
                       "Use a new log or restore the original query file.\n", idx > "/dev/stderr"
                failed = 1
                exit 2
            }
            next
        }
        in_section && matching && index($0, avg_prefix) == 1 {
            value = substr($0, length(avg_prefix) + 1)
            if (value !~ /^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$/) {
                printf "[Error] Invalid cached average for %s query %d\n", app, idx > "/dev/stderr"
                failed = 1
                exit 2
            }
            saved = value
            matching = 0
        }
        END {
            if (!failed && saved != "") print saved
        }
    ' "$log_file"
}

run_app() {
    local app="$1" graph="$2" sources="$3" query_file="$4" log_file="$5"
    local total="0" qidx=0 new_section=0
    local ts avg cached output rc

    while IFS= read -r ts || [[ -n "$ts" ]]; do
        ts="${ts%$'\r'}"
        [[ -z "${ts//[[:space:]]/}" ]] && continue
        [[ "$ts" =~ ^[[:space:]]*# ]] && continue

        if [[ ! "$ts" =~ ^-?[0-9]+$ ]]; then
            echo "[Error] Invalid timestamp: $ts" >&2
            return 1
        fi
        qidx=$((qidx + 1))

        cached=$(get_cached_avg "$app" "$qidx" "$ts" "$log_file") || return 1
        if [[ -n "$cached" ]]; then
            avg="$cached"
            echo "[$app] Query $qidx [$ts,$ts]: SKIP (cached $avg s)" >&2
        else
            if (( new_section == 0 )); then
                echo "========== $app ==========" >> "$log_file"
                new_section=1
            fi
            echo "[$app] Query $qidx [$ts,$ts]: RUN" >&2

            if [[ "$app" == "bfs_cover" ]]; then
                if output=$("$BIN_DIR/$app" "$graph" "$sources" "$ts" "$ts" 2>&1); then
                    rc=0
                else
                    rc=$?
                fi
            else
                if output=$("$BIN_DIR/$app" "$graph" "$ts" "$ts" 2>&1); then
                    rc=0
                else
                    rc=$?
                fi
            fi

            if (( rc != 0 )); then
                {
                    echo
                    echo "---------- Query $qidx [$ts,$ts] ----------"
                    printf '%s\n' "$output"
                    echo "[$app] failed_exit_code=$rc (will retry)"
                } >> "$log_file"
                echo "[Error] $app query $qidx failed (exit $rc)." >&2
                return 1
            fi

            # Validate the 3 measured rounds BEFORE committing a query.
            if ! avg=$(printf '%s\n' "$output" | awk -v expected="$EXPECTED_ROUNDS" '
                /^runtime[[:space:]]*:[[:space:]]*PBBS-time:/ {
                    if ($NF !~ /^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$/) bad = 1
                    sum += $NF
                    n++
                }
                END {
                    if (bad || n != expected) {
                        printf "[Error] Expected %d valid rounds, got %d\n", expected, n > "/dev/stderr"
                        exit 1
                    }
                    printf "%.9f", sum / n
                }
            '); then
                {
                    echo
                    echo "---------- Query $qidx [$ts,$ts] ----------"
                    printf '%s\n' "$output"
                    echo "[$app] invalid_runtime_output (will retry)"
                } >> "$log_file"
                return 1
            fi

            {
                echo
                echo "---------- Query $qidx [$ts,$ts] ----------"
                printf '%s\n' "$output"
                echo "[$app] avg_time_s=$avg"
            } >> "$log_file"
        fi

        total=$(awk -v a="$total" -v b="$avg" 'BEGIN { printf "%.9f", a+b }')
    done < "$query_file"

    if (( qidx == 0 )); then
        echo "[Error] No queries in $query_file" >&2
        return 1
    fi

    if ! grep -Fxq "[$app] total_time_s=$total" "$log_file"; then
        {
            echo "[$app] queries=$qidx"
            echo "[$app] total_time_s=$total"
        } >> "$log_file"
    fi

    printf '%s' "$total"
}

run_dataset() {
    local idx="$1" count="$2" name="$3" dir="$4"
    local dataset_path="$DATASET_DIR/$dir"
    local graph_file="$dataset_path/interval.txt.snap.ligra.symmetric"
    local query_file="$dataset_path/interval_query.txt"
    local sources_file="$dataset_path/sources.txt"
    local log_file="$LOG_DIR/$name.log"
    local sources actual_sources bfs_total cc_total kcore_total

    echo "[$idx/$count] Running $name..."

    for file in "$graph_file" "$query_file" "$sources_file"; do
        if [[ ! -f "$file" ]]; then
            echo "[Error] File not found: $file" >&2
            return 1
        fi
    done

    sources=$(head -n "$NUM_SOURCES" "$sources_file" | tr -d '\r' | paste -sd, -)
    actual_sources=$(awk -F, '{print NF}' <<< "$sources")
    if (( actual_sources != NUM_SOURCES )); then
        echo "[Error] Expected $NUM_SOURCES sources, got $actual_sources" >&2
        return 1
    fi

    if [[ -s "$log_file" ]]; then
        # Refuse to combine incompatible results under the same filename.
        local expected
        for expected in \
            "Dataset: $name" \
            "Graph: $graph_file" \
            "Query file: $query_file" \
            "Sources: $sources" \
            "Rounds: $EXPECTED_ROUNDS"; do
            if ! grep -Fxq "$expected" "$log_file"; then
                echo "[Error] Existing log metadata differs: $log_file" >&2
                echo "        Missing: $expected" >&2
                return 1
            fi
        done
        echo "[Resume] Using existing log: $log_file"
    else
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
    fi

    bfs_total=$(run_app "bfs_cover" "$graph_file" "$sources" "$query_file" "$log_file") || return 1
    cc_total=$(run_app "cc_cover" "$graph_file" "$sources" "$query_file" "$log_file") || return 1
    kcore_total=$(run_app "kcore_cover" "$graph_file" "$sources" "$query_file" "$log_file") || return 1

    # Do not duplicate a previously finished final summary.
    if ! (grep -Fxq "[total] bfs_s=$bfs_total" "$log_file" &&
          grep -Fxq "[total] cc_s=$cc_total" "$log_file" &&
          grep -Fxq "[total] kcore_s=$kcore_total" "$log_file"); then
        {
            echo
            echo "========== Total Query Time =========="
            echo "[total] bfs_s=$bfs_total"
            echo "[total] cc_s=$cc_total"
            echo "[total] kcore_s=$kcore_total"
            echo "======================================"
        } >> "$log_file"
    fi

    echo "[$idx/$count] Finished $name: BFS=$bfs_total s, CC=$cc_total s, KCore=$kcore_total s"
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

run_dataset 8 8 "reference"     "reference"

echo "[Done] All datasets finished."
