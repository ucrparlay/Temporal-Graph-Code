
#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# ============================================================
# Configuration
# ============================================================

# Existing CPAM benchmark logs.
# No benchmark executables are called.
CPAM_LOG_DIR="${CPAM_LOG_DIR:-$SCRIPT_DIR/../overall/log/interval_ours_cpam}"

# Number of independent BFS source queries.
NUM_SOURCES=10
EXPECTED_QUERIES=20

# Output summary.
OUTPUT_DIR="$SCRIPT_DIR/log/interval_ours_cpam"
mkdir -p "$OUTPUT_DIR"

OUTPUT_FILE="$OUTPUT_DIR/summary.txt"

declare -a BFS_SUMMARY=()
declare -a CC_SUMMARY=()
declare -a KCORE_SUMMARY=()

# ============================================================
# Read one value from [total] lines.
# ============================================================

read_total_field() {
    local log_file="$1"
    local key="$2"

    awk -v key="$key" '
        $1 == "[total]" {
            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")

                if (a[1] == key) {
                    value = a[2]
                    found = 1
                }
            }
        }

        END {
            if (!found || value == "") {
                printf \
                    "[Error] Missing [total] %s in %s\n", \
                    key, FILENAME > "/dev/stderr"
                exit 1
            }

            # Require a numeric field.
            if (value !~ /^[0-9]+([.][0-9]+)?([eE][+-]?[0-9]+)?$/ &&
                value !~ /^[.][0-9]+([eE][+-]?[0-9]+)?$/) {
                printf \
                    "[Error] Invalid [total] %s=%s in %s\n", \
                    key, value, FILENAME > "/dev/stderr"
                exit 1
            }

            printf "%.9f", value
        }
    ' "$log_file"
}

# ============================================================
# Check that the total summary contains every required field.
# ============================================================

has_complete_total() {
    local log_file="$1"

    awk '
        $1 == "[total]" {
            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")

                if (a[1] == "queries")
                    queries = 1
                else if (a[1] == "warm_extract_s")
                    extract = 1
                else if (a[1] == "bfs_s")
                    bfs = 1
                else if (a[1] == "cc_s")
                    cc = 1
                else if (a[1] == "kcore_s")
                    kcore = 1
            }
        }

        END {
            if (queries && extract && bfs && cc && kcore)
                exit 0

            exit 1
        }
    ' "$log_file"
}

# ============================================================
# Calculate algorithm-only runtime.
#
# BFS:
#   algorithm = total - NUM_SOURCES * warm_extract
#
# CC / KCore:
#   algorithm = total - warm_extract
# ============================================================

calculate_algorithm_only() {
    local total="$1"
    local extract="$2"
    local multiplier="$3"

    awk \
        -v total="$total" \
        -v extract="$extract" \
        -v multiplier="$multiplier" '
        BEGIN {
            result = total - multiplier * extract

            if (result < -0.000001) {
                printf \
                    "[Error] Negative algorithm time: %.9f\n", \
                    result > "/dev/stderr"
                exit 1
            }

            if (result < 0)
                result = 0

            printf "%.9f", result
        }
    '
}

# ============================================================
# Calculate ratio:
#
#   Ratio = Total / Algorithm-only
#
# If Algorithm-only is zero, output N/A.
# ============================================================

calculate_ratio() {
    local total="$1"
    local algorithm="$2"

    awk \
        -v total="$total" \
        -v algorithm="$algorithm" '
        BEGIN {
            if (algorithm <= 0) {
                printf "N/A"
            } else {
                printf "%.3fx", total / algorithm
            }
        }
    '
}

# ============================================================
# Append unavailable rows for one dataset.
# ============================================================

append_unavailable() {
    local name="$1"
    local status="$2"

    local row

    printf -v row \
        "%-18s %14s %14s %14s %12s" \
        "$name" "$status" "$status" "$status" "N/A"

    BFS_SUMMARY+=("$row")
    CC_SUMMARY+=("$row")
    KCORE_SUMMARY+=("$row")
}

# ============================================================
# Process one dataset.
# ============================================================

run_dataset() {
    local idx="$1"
    local total_datasets="$2"
    local name="$3"

    local log_file="$CPAM_LOG_DIR/$name.log"

    echo "[$idx/$total_datasets] Processing $name..."

    # --------------------------------------------------------
    # Missing log.
    # --------------------------------------------------------

    if [[ ! -f "$log_file" ]]; then
        echo "  [Missing] $log_file"

        append_unavailable "$name" "N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Empty log.
    # --------------------------------------------------------

    if [[ ! -s "$log_file" ]]; then
        echo "  [Empty] $log_file"

        append_unavailable "$name" "OOM/N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Incomplete / OOM log.
    # --------------------------------------------------------

    if ! has_complete_total "$log_file"; then
        echo "  [Incomplete/OOM] Missing total summary fields."

        append_unavailable "$name" "OOM/N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Read totals.
    # --------------------------------------------------------

    local queries
    local warm_extract
    local bfs_total
    local cc_total
    local kcore_total

    if ! queries="$(read_total_field "$log_file" "queries")" ||
       ! warm_extract="$(read_total_field \
           "$log_file" "warm_extract_s")" ||
       ! bfs_total="$(read_total_field "$log_file" "bfs_s")" ||
       ! cc_total="$(read_total_field "$log_file" "cc_s")" ||
       ! kcore_total="$(read_total_field "$log_file" "kcore_s")"; then

        echo "  [Invalid] Cannot parse total summary."

        append_unavailable "$name" "OOM/N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Verify query count.
    # --------------------------------------------------------

    if ! awk \
        -v q="$queries" \
        -v expected="$EXPECTED_QUERIES" '
        BEGIN {
            exit !(q == expected)
        }
    '; then

        echo "  [Incomplete] Queries=$queries, expected=$EXPECTED_QUERIES"

        append_unavailable "$name" "N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Extraction charged by algorithm.
    # --------------------------------------------------------

    local bfs_extract
    local cc_extract
    local kcore_extract

    bfs_extract="$(awk \
        -v e="$warm_extract" \
        -v n="$NUM_SOURCES" \
        'BEGIN { printf "%.9f", e*n }')"

    cc_extract="$warm_extract"
    kcore_extract="$warm_extract"

    # --------------------------------------------------------
    # Calculate algorithm-only times.
    # --------------------------------------------------------

    local bfs_algo
    local cc_algo
    local kcore_algo

    if ! bfs_algo="$(calculate_algorithm_only \
            "$bfs_total" "$warm_extract" "$NUM_SOURCES")" ||
       ! cc_algo="$(calculate_algorithm_only \
            "$cc_total" "$warm_extract" 1)" ||
       ! kcore_algo="$(calculate_algorithm_only \
            "$kcore_total" "$warm_extract" 1)"; then

        echo "  [Invalid] Algorithm-only time calculation failed."

        append_unavailable "$name" "N/A"
        return 0
    fi

    # --------------------------------------------------------
    # Calculate Total / Algorithm-only ratios.
    # --------------------------------------------------------

    local bfs_ratio
    local cc_ratio
    local kcore_ratio

    bfs_ratio="$(calculate_ratio "$bfs_total" "$bfs_algo")"
    cc_ratio="$(calculate_ratio "$cc_total" "$cc_algo")"
    kcore_ratio="$(calculate_ratio "$kcore_total" "$kcore_algo")"

    # --------------------------------------------------------
    # Store summary rows.
    # --------------------------------------------------------

    local bfs_row
    local cc_row
    local kcore_row

    printf -v bfs_row \
        "%-18s %14.6f %14.6f %14.6f %12s" \
        "$name" \
        "$bfs_total" \
        "$bfs_extract" \
        "$bfs_algo" \
        "$bfs_ratio"

    printf -v cc_row \
        "%-18s %14.6f %14.6f %14.6f %12s" \
        "$name" \
        "$cc_total" \
        "$cc_extract" \
        "$cc_algo" \
        "$cc_ratio"

    printf -v kcore_row \
        "%-18s %14.6f %14.6f %14.6f %12s" \
        "$name" \
        "$kcore_total" \
        "$kcore_extract" \
        "$kcore_algo" \
        "$kcore_ratio"

    BFS_SUMMARY+=("$bfs_row")
    CC_SUMMARY+=("$cc_row")
    KCORE_SUMMARY+=("$kcore_row")

    # --------------------------------------------------------
    # Per-dataset output.
    # --------------------------------------------------------

    echo "  Queries=$queries"
    echo "  Warm extract=${warm_extract}s"

    echo "  BFS:"
    echo "    total=${bfs_total}s"
    echo "    extract=${bfs_extract}s"
    echo "    algorithm=${bfs_algo}s"
    echo "    ratio=${bfs_ratio}"

    echo "  CC:"
    echo "    total=${cc_total}s"
    echo "    extract=${cc_extract}s"
    echo "    algorithm=${cc_algo}s"
    echo "    ratio=${cc_ratio}"

    echo "  KCore:"
    echo "    total=${kcore_total}s"
    echo "    extract=${kcore_extract}s"
    echo "    algorithm=${kcore_algo}s"
    echo "    ratio=${kcore_ratio}"
}

# ============================================================
# Print summary.
# ============================================================

print_summary() {
    local title="$1"
    shift

    echo
    echo "================ $title ================"

    printf "%-18s %14s %14s %14s %12s\n" \
        "Dataset" \
        "Total(s)" \
        "Extract(s)" \
        "Algorithm(s)" \
        "Ratio"

    echo "--------------------------------------------------------------------------------"

    for line in "$@"; do
        echo "$line"
    done
}

# ============================================================
# Run seven datasets.
# ============================================================

{
    echo "CPAM log directory: $CPAM_LOG_DIR"
    echo "BFS sources: $NUM_SOURCES"
    echo "Expected queries: $EXPECTED_QUERIES"
    echo "Ratio = Total / Algorithm-only"
    echo

    run_dataset 1 8 "flickr-growth"
    run_dataset 2 8 "youtube-growth"
    run_dataset 3 8 "stackoverflow"
    run_dataset 4 8 "reddit-reply"
    run_dataset 5 8 "btc-stream"
    run_dataset 6 8 "bitcoin"
    run_dataset 7 8 "wikipedia"
    run_dataset 8 8 "reference"

    print_summary \
        "CPAM BFS: Algorithm Only" \
        "${BFS_SUMMARY[@]}"

    print_summary \
        "CPAM CC: Algorithm Only" \
        "${CC_SUMMARY[@]}"

    print_summary \
        "CPAM KCore Dec.: Algorithm Only" \
        "${KCORE_SUMMARY[@]}"

    echo
    echo "=================================================================="
    echo "[Done] CPAM algorithm-only totals and ratios calculated."
    echo "No benchmarks were executed."

} | tee "$OUTPUT_FILE"

echo "[Saved] $OUTPUT_FILE"
