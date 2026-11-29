
#!/usr/bin/env bash
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="${ROOT_DIR:-$(realpath "$SCRIPT_DIR/../..")}"
DATASET_DIR="$(realpath "$DATASET_DIR")"

LOG_DIR="${SENS_LOG_DIR:-$SCRIPT_DIR/log/sensitivity}"
CSV_FILE="${SENS_CSV:-$LOG_DIR/sensitivity.csv}"

BIN_CC="${BIN_CC:-$ROOT_DIR/build/benchmark/run_cc}"
BIN_SCC="${BIN_SCC:-$ROOT_DIR/build/benchmark/run_scc}"
BIN_KCOREQ="${BIN_KCOREQ:-$ROOT_DIR/build/benchmark/run_kcore_query}"
BIN_INTERVAL="${BIN_INTERVAL:-$ROOT_DIR/build/benchmark/run}"
BIN_PC="${BIN_PC:-$ROOT_DIR/build/benchmark/run_pc}"

# ============================================================
# Settings
# ============================================================

ROUNDS="${ROUNDS:-3}"
WARMUP="${WARMUP:-1}"
PC_ROUNDS="${PC_ROUNDS:-5}"
PC_WARMUP="${PC_WARMUP:-1}"

KCORE_IMPL="${KCORE_IMPL:-auto}"
KCORE_SAMPLE_SLACK="${KCORE_SAMPLE_SLACK:-4096}"

PC_SAVE_ANSWERS="${PC_SAVE_ANSWERS:-0}"
FORCE="${FORCE:-0}"
MODELS="${MODELS:-timestamp,interval}"


DATASETS=(stackoverflow btc-stream)
RATIOS=(0.8 0.4 0.2 0.1)

# ============================================================
# Utilities
# ============================================================

require_file() {
    [[ -s "$1" ]] || {
        echo "[Error] Missing or empty: $1" >&2
        exit 1
    }
}

require_bin() {
    [[ -x "$1" ]] || {
        echo "[Error] Executable not found: $1" >&2
        exit 1
    }
}

# Skip successfully completed runs.
# The .ok marker is written only after successful parsing.
run_logged() {
    local log="$1"
    shift

    mkdir -p "$(dirname "$log")"

    if [[ "$FORCE" != "1" &&
          -s "$log" && -f "${log}.ok" ]]; then
        echo "[Skip] $log"
        return 0
    fi

    rm -f "${log}.ok"

    local tmp="${log}.tmp.$$"

    echo "[Run] $log"

    if "$@" > "$tmp" 2>&1; then
        mv -f "$tmp" "$log"
    else
        local rc=$?
        mv -f "$tmp" "$log"
        echo "[Error] exit=$rc; see $log" >&2
        return "$rc"
    fi
}

# Sum avg_time_s over 20 temporal windows.
parse_avg_sum() {
    local log="$1"
    local tag="$2"
    local multiplier="$3"

    awk -v tag="$tag" -v mul="$multiplier" '
        index($0, "[" tag "] avg_time_s=") == 1 {
            split($2, kv, "=")

            if (kv[1] == "avg_time_s" &&
                kv[2] ~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/) {
                sum += kv[2]
                n++
            }
        }

        END {
            if (n != 20) {
                printf "[Error] %s: expected 20 %s query times, got %d\n", FILENAME, tag, n > "/dev/stderr"
                exit 1
            }

            printf "%.9f\n", sum * mul
        }
    ' "$log"
}

# Timestamp k-core query:
# Use temporal_total_query_s directly.
parse_kcoreq() {
    awk '
        /^\[query_summary\]/ {
            for (i = 2; i <= NF; ++i) {
                split($i, kv, "=")

                if (kv[1] == "temporal_total_query_s") {
                    value = kv[2]
                    n++
                }
            }
        }

        END {
            if (n != 1 ||
                value !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/) {
                printf "[Error] Missing temporal_total_query_s in %s\n", FILENAME > "/dev/stderr"
                exit 1
            }

            printf "%.9f\n", value
        }
    ' "$1"
}

# PC:
# Read [pc_total] mode=temporal query_median_sum_s.
parse_pc() {
    local log="$1"
    local model="$2"

    awk -v model="$model" '
        /^\[pc_total\]/ {
            delete kv

            for (i = 2; i <= NF; ++i) {
                split($i, x, "=")
                kv[x[1]] = x[2]
            }

            if (kv["mode"] == "temporal" &&
                kv["graph_type"] == model) {
                result = kv["query_median_sum_s"]
                n++
            }
        }

        END {
            if (n != 1 ||
                result !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/) {
                printf "[Error] Expected one temporal pc_total in %s; got %d\n", FILENAME, n > "/dev/stderr"
                exit 1
            }

            printf "%.9f\n", result
        }
    ' "$log"
}

append_csv() {
    local dataset="$1"
    local model="$2"
    local ratio="$3"
    local app="$4"
    local seconds="$5"

    printf '%s,%s,%s,%s,%s\n' \
        "$dataset" "$model" "$ratio" "$app" "$seconds" \
        >> "$CSV_FILE"

    echo "[Result] $dataset $model ratio=$ratio $app = $seconds s"
}

# ============================================================
# Check executables
# ============================================================

require_bin "$BIN_PC"

if [[ ",$MODELS," == *,timestamp,* ]]; then
    require_bin "$BIN_CC"
    require_bin "$BIN_SCC"
    require_bin "$BIN_KCOREQ"
fi

if [[ ",$MODELS," == *,interval,* ]]; then
    require_bin "$BIN_INTERVAL"
fi

mkdir -p "$LOG_DIR" "$(dirname "$CSV_FILE")"

printf 'dataset,model,ratio,application,total_time_s\n' \
    > "$CSV_FILE"

echo "[Config] rounds=$ROUNDS PC_rounds=$PC_ROUNDS"
echo "[Config] datasets=${DATASETS[*]} ratios=${RATIOS[*]} models=$MODELS"
echo "[CSV] $CSV_FILE"

# ============================================================
# Main experiments
# ============================================================

for dataset in "${DATASETS[@]}"; do

    dir="$DATASET_DIR/$dataset"
    require_file "$dir/pc_pairs.txt"

    for ratio in "${RATIOS[@]}"; do

        # ====================================================
        # Timestamp graphs
        # CC / SCC / k-core Q. / PC
        # ====================================================

        if [[ ",$MODELS," == *,timestamp,* ]]; then

            graph_bin="$dir/timestamp.bin"
            graph_txt="$dir/timestamp.txt"
            query="$dir/timestamp_query${ratio}.txt"
            k_file="$dir/kcore_k.txt"

            for f in "$graph_bin" "$graph_txt" "$query" "$k_file"; do
                require_file "$f"
            done

            base="$LOG_DIR/$dataset/timestamp/$ratio"

            # ------------------------------------------------
            # CC
            # ------------------------------------------------

            log="$base/cc.log"

            run_logged "$log" "$BIN_CC" \
                --graph_type=timestamp \
                --graph_name="$dataset" \
                --input="$graph_bin" \
                --format=bin \
                --query_file="$query" \
                --rounds="$ROUNDS" \
                --warmup_rounds="$WARMUP" \
                --bidirectional=true \
                --modes=temporal

            seconds="$(parse_avg_sum "$log" temporal_cc 1)"
            append_csv "$dataset" timestamp "$ratio" CC "$seconds"
            touch "${log}.ok"

            # ------------------------------------------------
            # SCC
            # ------------------------------------------------

            log="$base/scc.log"

            run_logged "$log" "$BIN_SCC" \
                --graph_type=timestamp \
                --graph_name="$dataset" \
                --input="$graph_bin" \
                --format=bin \
                --query_file="$query" \
                --rounds="$ROUNDS" \
                --warmup_rounds="$WARMUP" \
                --bidirectional=false \
                --modes=temporal

            seconds="$(parse_avg_sum "$log" temporal_scc 1)"
            append_csv "$dataset" timestamp "$ratio" SCC "$seconds"
            touch "${log}.ok"

            # ------------------------------------------------
            # k-core query
            # ------------------------------------------------

            log="$base/kcoreq.log"

            run_logged "$log" "$BIN_KCOREQ" \
                --graph_type=timestamp \
                --graph_name="$dataset" \
                --input="$graph_bin" \
                --format=bin \
                --query_file="$query" \
                --k_file="$k_file" \
                --rounds="$ROUNDS" \
                --warmup_rounds="$WARMUP" \
                --bidirectional=true \
                --modes=temporal \
                --kcore_k_impl="$KCORE_IMPL" \
                --kcore_k_sample_slack="$KCORE_SAMPLE_SLACK"

            seconds="$(parse_kcoreq "$log")"
            append_csv "$dataset" timestamp "$ratio" "k-core Q." "$seconds"
            touch "${log}.ok"

            # ------------------------------------------------
            # PC
            # ------------------------------------------------

            log="$base/pc.log"

            pc_args=(
                --graph_name="$dataset"
                --graph_type=timestamp
                --input="$graph_txt"
                --format=txt
                --query_file="$query"
                --pc_pairs_file="$dir/pc_pairs.txt"
                --modes=temporal
                --bidirectional=true
                --verify_modes=false
                --rounds="$PC_ROUNDS"
                --warmup_rounds="$PC_WARMUP"
            )

            if [[ "$PC_SAVE_ANSWERS" == "1" ]]; then
                mkdir -p "$base/answers"
                pc_args+=(--answers_prefix="$base/answers/pc")
            fi

            run_logged "$log" "$BIN_PC" "${pc_args[@]}"

            seconds="$(parse_pc "$log" timestamp)"
            append_csv "$dataset" timestamp "$ratio" PC "$seconds"
            touch "${log}.ok"

        fi

        # ====================================================
        # Interval graphs
        # BFS / CC / k-core decomposition / PC
        # ====================================================

        if [[ ",$MODELS," == *,interval,* ]]; then

            graph_bin="$dir/interval${ratio}.bin"
            graph_txt="$dir/interval${ratio}.txt"
            query="$dir/interval_query.txt"
            sources="$dir/sources.txt"

            for f in "$graph_bin" "$graph_txt" "$query" "$sources"; do
                require_file "$f"
            done

            base="$LOG_DIR/$dataset/interval/$ratio"

            # Reuse the same 20 point queries.
            queries="$(paste -sd, "$query" | tr -d '\r')"

            [[ -n "$queries" ]] || {
                echo "[Error] No interval queries in $query" >&2
                exit 1
            }

            # ------------------------------------------------
            # BFS / CC / k-core decomposition
            # ------------------------------------------------

            log="$base/algorithms.log"

            run_logged "$log" "$BIN_INTERVAL" \
                --graph_type=interval \
                --graph_name="$dataset" \
                --input="$graph_bin" \
                --format=bin \
                --ts_start_seq="$queries" \
                --ts_end_seq="$queries" \
                --sources_file="$sources" \
                --num_sources=10 \
                --rounds="$ROUNDS" \
                --warmup_rounds="$WARMUP" \
                --bidirectional=true \
                --interval_container=interval_tree

            bfs_s="$(parse_avg_sum "$log" temporal_bfs 10)"
            cc_s="$(parse_avg_sum "$log" temporal_cc 1)"
            kcore_s="$(parse_avg_sum "$log" temporal_kcore_hb 1)"

            append_csv "$dataset" interval "$ratio" BFS "$bfs_s"
            append_csv "$dataset" interval "$ratio" CC "$cc_s"
            append_csv "$dataset" interval "$ratio" "k-core Dec." "$kcore_s"

            touch "${log}.ok"

            # ------------------------------------------------
            # PC
            # ------------------------------------------------

            log="$base/pc.log"

            pc_args=(
                --graph_name="$dataset"
                --graph_type=interval
                --input="$graph_txt"
                --format=iv_tsv
                --query_file="$query"
                --pc_pairs_file="$dir/pc_pairs.txt"
                --modes=temporal
                --bidirectional=true
                --verify_modes=false
                --rounds="$PC_ROUNDS"
                --warmup_rounds="$PC_WARMUP"
            )

            if [[ "$PC_SAVE_ANSWERS" == "1" ]]; then
                mkdir -p "$base/answers"
                pc_args+=(--answers_prefix="$base/answers/pc")
            fi

            run_logged "$log" "$BIN_PC" "${pc_args[@]}"

            seconds="$(parse_pc "$log" interval)"
            append_csv "$dataset" interval "$ratio" PC "$seconds"
            touch "${log}.ok"

        fi

    done
done

echo "[Done] Sensitivity experiments complete."
echo "[Done] CSV: $CSV_FILE"
echo "[Done] Data rows: $(( $(wc -l < "$CSV_FILE") - 1 ))"
