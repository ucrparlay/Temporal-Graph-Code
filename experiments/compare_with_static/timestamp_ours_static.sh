
#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BIN_CC="$SCRIPT_DIR/../../build/benchmark/run_cc"
BIN_SCC="$SCRIPT_DIR/../../build/benchmark/run_scc"
BIN_KCOREQ="$SCRIPT_DIR/../../build/benchmark/run_kcore_query"

LOG_DIR="$SCRIPT_DIR/log/timestamp_ours_static"

TEMPORAL_CC_DIR="$SCRIPT_DIR/../overall/log/timestamp_ours_cc"
TEMPORAL_SCC_DIR="$SCRIPT_DIR/../overall/log/timestamp_ours_scc"
TEMPORAL_KCOREQ_DIR="$SCRIPT_DIR/../overall/log/timestamp_ours_kcoreq"

mkdir -p "$LOG_DIR/cc" "$LOG_DIR/scc" "$LOG_DIR/kcoreq"

declare -a CC_SUMMARY=()
declare -a SCC_SUMMARY=()
declare -a KCOREQ_SUMMARY=()

# ============================================================
# Configuration
# ============================================================

ROUNDS=3
WARMUP_ROUNDS=1

# 1: reuse complete static logs
# 0: rerun all static benchmarks
RESUME="${RESUME:-1}"

# Verify Temporal and Static KCoreQ results.
VERIFY_KCORE="${VERIFY_KCORE:-1}"

# ============================================================
# Log tag mapping
# ============================================================

get_tag() {
    local mode="$1"
    local algo="$2"

    case "$algo" in
        cc)
            echo "${mode}_cc"
            ;;
        scc)
            echo "${mode}_scc"
            ;;
        kcoreq)
            echo "${mode}_kcore_k"
            ;;
        *)
            echo "[Error] Unknown algorithm: $algo" >&2
            return 1
            ;;
    esac
}

# ============================================================
# Count algorithm result lines
# ============================================================

count_results() {
    local log_file="$1"
    local tag="$2"

    awk -v tag="$tag" '
        {
            matched = ($1 == "[" tag "]")

            if (tag == "static_scc" &&
                $1 ~ /^\[static_scc_[^]]+\]$/) {
                matched = 1
            }

            if (tag == "temporal_scc" &&
                $1 ~ /^\[temporal_scc_[^]]+\]$/) {
                matched = 1
            }

            if (matched && $2 ~ /^avg_time_s=/) {
                count++
            }
        }

        END {
            print count + 0
        }
    ' "$log_file"
}

# ============================================================
# Sum algorithm-only avg_time_s
# ============================================================

sum_algorithm_time() {
    local log_file="$1"
    local tag="$2"
    local expected="$3"

    awk -v tag="$tag" -v expected="$expected" '
        {
            matched = ($1 == "[" tag "]")

            if (tag == "static_scc" &&
                $1 ~ /^\[static_scc_[^]]+\]$/) {
                matched = 1
            }

            if (tag == "temporal_scc" &&
                $1 ~ /^\[temporal_scc_[^]]+\]$/) {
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
                printf \
                    "[Error] %s: found %d queries, expected %d\n", \
                    tag, count, expected > "/dev/stderr"
                exit 1
            }

            printf "%.9f", sum
        }
    ' "$log_file"
}

# ============================================================
# Count query file entries
# ============================================================

count_entries() {
    awk '
        NF && $1 !~ /^#/ {
            count++
        }

        END {
            print count + 0
        }
    ' "$1"
}

# ============================================================
# Verify KCoreQ correctness
#
# Compare:
#   qid
#   window_id
#   k_id
#   ts_start
#   ts_end
#   k
#   kcore_size
#
# Parse each log independently, then compare query records.
# ============================================================

verify_kcore_results() {
    local temporal_log="$1"
    local static_log="$2"
    local expected="$3"

    local temporal_results
    local static_results

    temporal_results="$(mktemp)"
    static_results="$(mktemp)"

    extract_kcore_results() {
        local log_file="$1"
        local mode="$2"

        awk -v mode="$mode" '
            function get_value(name,    i, a) {
                for (i = 2; i <= NF; ++i) {
                    split($i, a, "=")

                    if (a[1] == name) {
                        return a[2]
                    }
                }

                return ""
            }

            $1 == "[query_begin]" {
                qid = get_value("qid")
                window_id = get_value("window_id")
                k_id = get_value("k_id")
                ts_start = get_value("ts_start")
                ts_end = get_value("ts_end")
                query_k = get_value("k")
                next
            }

            $1 == "[" mode "_kcore_k]" &&
            $2 ~ /^avg_time_s=/ {

                result_k = get_value("k")
                result_size = get_value("kcore_size")

                if (qid == "" ||
                    window_id == "" ||
                    k_id == "" ||
                    ts_start == "" ||
                    ts_end == "" ||
                    query_k == "" ||
                    result_k == "" ||
                    result_size == "") {

                    print "[Error] Incomplete KCoreQ record" \
                        > "/dev/stderr"
                    exit 1
                }

                if (query_k != result_k) {
                    printf \
                        "[Error] Query k mismatch: qid=%s begin=%s result=%s\n", \
                        qid, query_k, result_k \
                        > "/dev/stderr"
                    exit 1
                }

                printf "%s %s %s %s %s %s %s\n", \
                    qid, window_id, k_id, ts_start, ts_end, \
                    result_k, result_size

                count++
            }
        ' "$log_file"
    }

    if ! extract_kcore_results \
        "$temporal_log" "temporal" > "$temporal_results"; then
        rm -f "$temporal_results" "$static_results"
        return 1
    fi

    if ! extract_kcore_results \
        "$static_log" "static" > "$static_results"; then
        rm -f "$temporal_results" "$static_results"
        return 1
    fi

    local n_temporal
    local n_static

    n_temporal="$(wc -l < "$temporal_results")"
    n_static="$(wc -l < "$static_results")"

    if (( n_temporal != expected || n_static != expected )); then
        echo "[Error] KCoreQ result count mismatch:" >&2
        echo "  Temporal=$n_temporal" >&2
        echo "  Static=$n_static" >&2
        echo "  Expected=$expected" >&2

        rm -f "$temporal_results" "$static_results"
        return 1
    fi

    # Compare records in query order.
    if ! awk '
        FNR == NR {
            tqid[FNR] = $1
            twindow[FNR] = $2
            tkid[FNR] = $3
            tstart[FNR] = $4
            tend[FNR] = $5
            tk[FNR] = $6
            tsize[FNR] = $7
            next
        }

        {
            i = FNR

            if (tqid[i] != $1 ||
                twindow[i] != $2 ||
                tkid[i] != $3 ||
                tstart[i] != $4 ||
                tend[i] != $5 ||
                tk[i] != $6 ||
                tsize[i] != $7) {

                printf \
                    "[Mismatch] qid=%s window=%s k=%s temporal_size=%s static_size=%s\n", \
                    $1, $2, $6, tsize[i], $7 \
                    > "/dev/stderr"

                errors++
            }
        }

        END {
            if (errors > 0) {
                printf \
                    "[Error] %d KCoreQ mismatches\n", \
                    errors > "/dev/stderr"
                exit 1
            }
        }
    ' "$temporal_results" "$static_results"; then
        rm -f "$temporal_results" "$static_results"
        return 1
    fi

    rm -f "$temporal_results" "$static_results"

    echo "  [Verify] KCoreQ: all $expected queries match."
}

# ============================================================
# KCoreQ performance profile
#
# Exclude warmup; include measured rounds only.
# ============================================================

profile_kcore() {
    local log_file="$1"
    local type="$2"

    awk -v type="$type" '
        function get_value(name,    i, a) {
            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")

                if (a[1] == name) {
                    return a[2]
                }
            }

            return ""
        }

        $1 == "[kcore_profile]" {
            profile_type = get_value("type")

            if (profile_type == type) {
                filter = get_value("filter_ms") + 0
                build = get_value("build_ms") + 0
                peel = get_value("peel_ms") + 0
                cleanup = get_value("cleanup_ms") + 0
                candidates = get_value("candidates") + 0

                pending = 1
            }

            next
        }

        $1 == "[" type "_kcore_k]" &&
        $2 ~ /^warmup=/ {
            pending = 0
            next
        }

        $1 == "[" type "_kcore_k]" &&
        $2 ~ /^round=/ {
            if (pending) {
                filter_sum += filter
                build_sum += build
                peel_sum += peel
                cleanup_sum += cleanup
                candidates_sum += candidates

                count++
                pending = 0
            }
        }

        END {
            if (count > 0) {
                printf \
                    "  [Profile] %-8s filter=%.3f ms build=%.3f ms peel=%.3f ms cleanup=%.3f ms avg_candidates=%.1f rounds=%d\n", \
                    type, \
                    filter_sum/count, \
                    build_sum/count, \
                    peel_sum/count, \
                    cleanup_sum/count, \
                    candidates_sum/count, \
                    count
            } else {
                printf \
                    "  [Profile] %-8s unavailable\n", type
            }
        }
    ' "$log_file"
}

# ============================================================
# Run one algorithm on one dataset
# ============================================================

run_case() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"
    local algo="$5"

    local bin
    local bidirectional
    local temporal_dir

    case "$algo" in
        cc)
            bin="$BIN_CC"
            bidirectional=true
            temporal_dir="$TEMPORAL_CC_DIR"
            ;;
        scc)
            bin="$BIN_SCC"
            bidirectional=false
            temporal_dir="$TEMPORAL_SCC_DIR"
            ;;
        kcoreq)
            bin="$BIN_KCOREQ"
            bidirectional=true
            temporal_dir="$TEMPORAL_KCOREQ_DIR"
            ;;
        *)
            echo "[Error] Unknown algorithm: $algo" >&2
            exit 1
            ;;
    esac

    local graph_file="$DATASET_DIR/$dir/timestamp.bin"
    local query_file="$DATASET_DIR/$dir/timestamp_query.txt"
    local k_file="$DATASET_DIR/$dir/kcore_k.txt"

    local log_file="$LOG_DIR/$algo/$name.log"
    local temporal_log="$temporal_dir/$name.log"

    local static_tag
    local temporal_tag

    static_tag="$(get_tag static "$algo")"
    temporal_tag="$(get_tag temporal "$algo")"

    echo "[$idx/$total] Running $name ($algo)..."

    # --------------------------------------------------------
    # Check input files
    # --------------------------------------------------------

    local required_files=(
        "$graph_file"
        "$query_file"
        "$temporal_log"
    )

    if [[ "$algo" == "kcoreq" ]]; then
        required_files+=("$k_file")
    fi

    for file in "${required_files[@]}"; do
        if [[ ! -f "$file" ]]; then
            echo "[Error] Missing file: $file" >&2
            exit 1
        fi
    done

    # --------------------------------------------------------
    # Query count
    # --------------------------------------------------------

    local num_windows
    local num_queries

    num_windows="$(count_entries "$query_file")"
    num_queries="$num_windows"

    if [[ "$algo" == "kcoreq" ]]; then
        local num_ks
        num_ks="$(count_entries "$k_file")"

        num_queries=$((num_windows * num_ks))
    fi

    if (( num_queries <= 0 )); then
        echo "[Error] No queries for $name ($algo)" >&2
        exit 1
    fi

    echo "  Queries: $num_queries"

    # --------------------------------------------------------
    # Verify Temporal log
    # --------------------------------------------------------

    local temporal_count

    temporal_count="$(count_results \
        "$temporal_log" "$temporal_tag")"

    if (( temporal_count != num_queries )); then
        echo "[Error] Temporal log incomplete:" >&2
        echo "  File: $temporal_log" >&2
        echo "  Found: $temporal_count" >&2
        echo "  Expected: $num_queries" >&2
        exit 1
    fi

    # --------------------------------------------------------
    # Prepare Static arguments
    # --------------------------------------------------------

    local args=(
        --graph_type=timestamp
        --graph_name="$name"
        --input="$graph_file"
        --format=bin
        --query_file="$query_file"
        --rounds="$ROUNDS"
        --warmup_rounds="$WARMUP_ROUNDS"
        --bidirectional="$bidirectional"
        --modes=static
    )

    if [[ "$algo" == "kcoreq" ]]; then
        args+=(--k_file="$k_file")
    fi

    # --------------------------------------------------------
    # Resume support
    # --------------------------------------------------------

    local should_run=1

    if [[ "$RESUME" == "1" && -f "$log_file" ]]; then
        local existing_count

        existing_count="$(count_results \
            "$log_file" "$static_tag")"

        if (( existing_count == num_queries )); then
            should_run=0

            echo "  [Skip] Existing complete static log."
        else
            echo "  [Resume] Incomplete static log:"
            echo "    Found: $existing_count"
            echo "    Expected: $num_queries"
        fi
    fi

    # --------------------------------------------------------
    # Run Static benchmark when needed
    # --------------------------------------------------------

    if (( should_run == 1 )); then
        if [[ ! -x "$bin" ]]; then
            echo "[Error] Executable missing: $bin" >&2
            exit 1
        fi

        echo "  [Run] Static benchmark..."

        "$bin" "${args[@]}" > "$log_file" 2>&1
    fi

    # --------------------------------------------------------
    # Algorithm-only totals
    # --------------------------------------------------------

    local static_total
    local temporal_total

    static_total="$(sum_algorithm_time \
        "$log_file" "$static_tag" "$num_queries")"

    temporal_total="$(sum_algorithm_time \
        "$temporal_log" "$temporal_tag" "$num_queries")"

    # --------------------------------------------------------
    # KCoreQ correctness and profile
    # --------------------------------------------------------

    if [[ "$algo" == "kcoreq" ]]; then
        if [[ "$VERIFY_KCORE" == "1" ]]; then
            verify_kcore_results \
                "$temporal_log" "$log_file" "$num_queries"
        fi

        echo "  [KCoreQ breakdown]"

        profile_kcore "$temporal_log" "temporal"
        profile_kcore "$log_file" "static"
    fi

    # --------------------------------------------------------
    # Temporal / Static
    # --------------------------------------------------------

    local ratio

    ratio="$(awk \
        -v t="$temporal_total" \
        -v s="$static_total" '
        BEGIN {
            if (s <= 0) {
                print "[Error] Static time must be positive" \
                    > "/dev/stderr"
                exit 1
            }

            printf "%.6f", t / s
        }
    ')"

    # --------------------------------------------------------
    # Append comparison summary
    # --------------------------------------------------------

    {
        echo
        echo "========== Temporal vs Static =========="
        echo "[total] queries=$num_queries"
        echo "[temporal] ${algo}_s=$temporal_total"
        echo "[static_algorithm_only] ${algo}_s=$static_total"
        echo "[ratio] ${algo}=$ratio"
        echo "========================================"
    } >> "$log_file"

    # --------------------------------------------------------
    # Store summary
    # --------------------------------------------------------

    local summary

    printf -v summary \
        "%-18s %14.6f %14.6f %12.4fx" \
        "$name" "$temporal_total" "$static_total" "$ratio"

    case "$algo" in
        cc)
            CC_SUMMARY+=("$summary")
            ;;
        scc)
            SCC_SUMMARY+=("$summary")
            ;;
        kcoreq)
            KCOREQ_SUMMARY+=("$summary")
            ;;
    esac

    echo "[$idx/$total] Finished $name ($algo): Temporal=${temporal_total}s Static=${static_total}s Ratio=${ratio}x"
}

# ============================================================
# Dataset runner
# ============================================================

run_dataset() {
    local idx="$1"
    local total="$2"
    local name="$3"
    local dir="$4"

    run_case "$idx" "$total" "$name" "$dir" "cc"
    run_case "$idx" "$total" "$name" "$dir" "scc"
    run_case "$idx" "$total" "$name" "$dir" "kcoreq"
}

# ============================================================
# Print summary
# ============================================================

print_summary() {
    local title="$1"
    shift

    echo
    echo "================ $title ================"

    printf "%-18s %14s %14s %13s\n" \
        "Dataset" "Temporal(s)" "Static(s)" "Speedup"

    echo "------------------------------------------------------------------"

    for line in "$@"; do
        echo "$line"
    done
}

# ============================================================
# Run seven datasets
# ============================================================

run_dataset 1 7 "flickr-growth"   "growth"
run_dataset 2 7 "youtube"  "youtube"
run_dataset 3 7 "stackoverflow"   "stackoverflow"
run_dataset 4 7 "reddit-reply"    "reddit"
run_dataset 5 7 "btc-stream"      "btc-stream"
#run_dataset 6 7 "bitcoin"         "bitcoin"
#run_dataset 7 7 "wikipedia"       "wikipedia"
#run_dataset 8 8 "reference"    "reference"

# ============================================================
# Final summaries
# ============================================================

print_summary \
    "Timestamp CC: Temporal / Static" \
    "${CC_SUMMARY[@]}"

print_summary \
    "Timestamp SCC: Temporal / Static" \
    "${SCC_SUMMARY[@]}"

print_summary \
    "Timestamp KCoreQ: Temporal / Static" \
    "${KCOREQ_SUMMARY[@]}"

echo
echo "=================================================================="
echo "[Done] All datasets finished."
