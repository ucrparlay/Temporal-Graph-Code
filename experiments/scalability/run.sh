
#!/usr/bin/env bash
# Scalability Benchmark
# Outputs:
#   log/scalability/raw.csv
#   log/scalability/speedup.csv
#   log/scalability/logs/<app>/<dataset>/t<N>.log
set -euo pipefail
ulimit -s unlimited

: "${DATASET_DIR:?Please set DATASET_DIR first}"

DATASET_DIR="$(realpath "$DATASET_DIR")"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BIN_DIR="$SCRIPT_DIR/../../build/benchmark"
LOG_DIR="$SCRIPT_DIR/log/scalability"

DATASETS=(
    youtube
    stackoverflow
)

THREADS=(
    1 2 4 8 16 24 32 48 64 96 128 192
)

APPS=(
    timestamp_cc
    timestamp_scc
    timestamp_kcoreq
    interval_it
    interval_cpam
)

ROUNDS=3
WARMUP_ROUNDS=1

CPAM_ROUNDS=1
CPAM_WARMUP=0

NUM_SOURCES=10

KCORE_IMPL=auto
KCORE_SAMPLE_SLACK=4096

# Set to interleave if you want NUMA memory interleaving.
NUMA_POLICY=none

HEARTBEAT=30
SLEEP_BETWEEN=0

# ---------------- SETUP ----------------

mkdir -p "$LOG_DIR"
LOG_DIR="$(realpath "$LOG_DIR")"

RAW="$LOG_DIR/raw.csv"
SUMMARY="$LOG_DIR/speedup.csv"

printf 'dataset,threads,app,metric,seconds,status,log\n' > "$RAW"

name_of() {
    case "$1" in
        growth) echo "flickr-growth" ;;
        youtube) echo "youtube-growth" ;;
        reddit) echo "reddit-reply" ;;
        *) echo "$1" ;;
    esac
}

record() {
    local dataset="$1"
    local p="$2"
    local app="$3"
    local metric="$4"
    local seconds="$5"
    local status="$6"
    local log="$7"

    printf '%s,%s,%s,%s,%s,%s,%s\n' \
        "$dataset" "$p" "$app" "$metric" \
        "$seconds" "$status" "$log" >> "$RAW"

    printf '    %-8s %-12s %s\n' \
        "$metric" "$status" "${seconds:-N/A}"
}

# ---------------- PARSERS ----------------

sum_metric() {
    local file="$1"
    local tag="$2"

    awk -v tag="$tag" '
        $1 == "[" tag "]" && $2 ~ /^avg_time_s=/ {
            split($2, a, "=")
            sum += a[2]
            n++
        }
        END {
            if (n == 0) exit 2
            printf "%.9f %d\n", sum, n
        }
    ' "$file"
}

parse_timestamp() {
    local file="$1"
    local p="$2"
    local dataset="$3"
    local app="$4"
    local metric="$5"
    local tag="$6"

    local output value n

    if output="$(sum_metric "$file" "$tag")"; then
        read -r value n <<< "$output"

        record "$dataset" "$p" "$app" \
            "$metric" "$value" ok "$file"

        echo "[parsed] queries=$n ${metric}_s=$value" \
            >> "$file"
    else
        record "$dataset" "$p" "$app" \
            "$metric" "" parse_error "$file"
    fi
}

parse_kcoreq() {
    local file="$1"
    local p="$2"
    local dataset="$3"
    local app="$4"

    local output value n

    if output="$(awk '
        /^\[query_summary\]/ {
            count++

            for (i = 2; i <= NF; ++i) {
                split($i, a, "=")

                if (a[1] == "temporal_total_query_s") {
                    time = a[2]
                    found = 1
                }

                if (a[1] == "num_queries") {
                    n = a[2]
                    found_n = 1
                }
            }
        }

        END {
            if (count != 1 || !found || !found_n || n <= 0)
                exit 2

            printf "%.9f %s\n", time, n
        }
    ' "$file")"; then

        read -r value n <<< "$output"

        record "$dataset" "$p" "$app" \
            kcoreq "$value" ok "$file"

        echo "[parsed] queries=$n kcoreq_s=$value" \
            >> "$file"
    else
        record "$dataset" "$p" "$app" \
            kcoreq "" parse_error "$file"
    fi
}

parse_interval_it() {
    local file="$1"
    local p="$2"
    local dataset="$3"
    local app="$4"

    local tags=(
        temporal_bfs
        temporal_cc
        temporal_kcore_hb
    )

    local metrics=(
        bfs
        cc
        kcore
    )

    local i output value n

    for i in 0 1 2; do
        if output="$(sum_metric "$file" "${tags[$i]}")"; then
            read -r value n <<< "$output"

            if [[ "${metrics[$i]}" == bfs ]]; then
                value="$(awk \
                    -v x="$value" \
                    -v k="$NUM_SOURCES" \
                    'BEGIN {printf "%.9f", x*k}')"
            fi

            record "$dataset" "$p" "$app" \
                "${metrics[$i]}" "$value" ok "$file"
        else
            record "$dataset" "$p" "$app" \
                "${metrics[$i]}" "" parse_error "$file"
        fi
    done
}

parse_interval_cpam() {
    local file="$1"
    local p="$2"
    local dataset="$3"
    local app="$4"

    local result

    if ! result="$(awk '
        function getval(key, i, a) {
            for (i = 1; i <= NF; i++) {
                if (index($i, key "=") == 1) {
                    split($i, a, "=")
                    return a[2] + 0
                }
            }
            return -1
        }

        function flush_query() {
            if (!active)
                return

            if (!ex || !cc || !kc || !bf) {
                bad = 1
                return
            }

            ec += extract
            c += extract + cct
            k += extract + kct
            b += extract + bft
            nq++
        }

        /^========== Query [0-9]+\/[0-9]+/ {
            flush_query()

            active = 1
            ex = cc = kc = bf = 0
            extract = 0
            next
        }

        active && /^\[extract\] / {
            x = getval("extract_s")

            if (x >= 0) {
                if (!ex || x < extract)
                    extract = x
                ex = 1
            }
            next
        }

        active && /^\[static_cc\] avg_time_s=/ {
            x = getval("avg_time_s")
            if (x >= 0) {
                cct = x
                cc = 1
            }
            next
        }

        active && /^\[static_kcore_hb\] avg_time_s=/ {
            x = getval("avg_time_s")
            if (x >= 0) {
                kct = x
                kc = 1
            }
            next
        }

        active && /^\[static_bfs\] avg_time_s=/ {
            x = getval("avg_time_s")
            if (x >= 0) {
                bft = x
                bf = 1
            }
            next
        }

        END {
            flush_query()

            if (bad || nq == 0)
                exit 2

            printf "%.9f %.9f %.9f %.9f %d\n", \
                b, c, k, ec, nq
        }
    ' "$file")"; then

        for metric in bfs cc kcore; do
            record "$dataset" "$p" "$app" \
                "$metric" "" parse_error "$file"
        done
        return
    fi

    local bfs cc kcore extract nq

    read -r bfs cc kcore extract nq <<< "$result"

    bfs="$(awk \
        -v x="$bfs" \
        -v k="$NUM_SOURCES" \
        'BEGIN {printf "%.9f", x*k}')"

    record "$dataset" "$p" "$app" bfs "$bfs" ok "$file"
    record "$dataset" "$p" "$app" cc "$cc" ok "$file"
    record "$dataset" "$p" "$app" kcore "$kcore" ok "$file"

    echo "[parsed] queries=$nq warm_extract_s=$extract" \
        >> "$file"
}

# ---------------- RUN ONE BENCHMARK ----------------

run_one() {
    local dataset="$1"
    local p="$2"
    local app="$3"

    local name
    name="$(name_of "$dataset")"

    local dir="$DATASET_DIR/$dataset"
    local log="$LOG_DIR/logs/$app/$name/t${p}.log"

    mkdir -p "$(dirname "$log")"

    local input b queries
    local -a args cmd prefix

    case "$app" in

        timestamp_cc|timestamp_scc|timestamp_kcoreq)
            input="$dir/timestamp.bin"

            case "$app" in
                timestamp_cc)
                    b="$BIN_DIR/run_cc"
                    ;;
                timestamp_scc)
                    b="$BIN_DIR/run_scc"
                    ;;
                timestamp_kcoreq)
                    b="$BIN_DIR/run_kcore_query"
                    ;;
            esac

            args=(
                --graph_type=timestamp
                --graph_name="$name"
                --input="$input"
                --format=bin
                --query_file="$dir/timestamp_query.txt"
                --rounds="$ROUNDS"
                --warmup_rounds="$WARMUP_ROUNDS"
                --modes=temporal
            )

            if [[ "$app" == timestamp_scc ]]; then
                args+=(--bidirectional=false)
            else
                args+=(--bidirectional=true)
            fi

            if [[ "$app" == timestamp_kcoreq ]]; then
                args+=(
                    --k_file="$dir/kcore_k.txt"
                    --kcore_k_impl="$KCORE_IMPL"
                    --kcore_k_sample_slack="$KCORE_SAMPLE_SLACK"
                )
            fi
            ;;

        interval_it|interval_cpam)
            input="$dir/interval.bin"
            b="$BIN_DIR/run"

            queries="$(paste -sd, "$dir/interval_query.txt")"

            args=(
                --graph_type=interval
                --graph_name="$name"
                --input="$input"
                --format=bin
                --ts_start_seq="$queries"
                --ts_end_seq="$queries"
                --sources_file="$dir/sources.txt"
                --num_sources="$NUM_SOURCES"
                --bidirectional=true
            )

            if [[ "$app" == interval_it ]]; then
                args+=(
                    --rounds="$ROUNDS"
                    --warmup_rounds="$WARMUP_ROUNDS"
                    --interval_container=interval_tree
                )
            else
                args+=(
                    --rounds="$CPAM_ROUNDS"
                    --warmup_rounds="$CPAM_WARMUP"
                    --interval_container=cpam
                    --modes=static
                )
            fi
            ;;

        *)
            echo "[Error] Unknown app: $app" >&2
            return 2
            ;;
    esac

    if [[ ! -x "$b" || ! -s "$input" ]]; then
        echo "[Error] Missing binary or graph: $b $input" >&2
        return 3
    fi

    if [[ "$app" == timestamp_* ]]; then
        [[ -s "$dir/timestamp_query.txt" ]] || return 3
    else
        [[ -s "$dir/interval_query.txt" ]] || return 3
        [[ -s "$dir/sources.txt" ]] || return 3
    fi

    if [[ "$app" == timestamp_kcoreq ]]; then
        [[ -s "$dir/kcore_k.txt" ]] || return 3
    fi

    prefix=()

    if [[ "$NUMA_POLICY" == interleave ]]; then
        prefix=(numactl --interleave=all)
    fi

    cmd=("${prefix[@]}" "$b" "${args[@]}")

    {
        echo "# dataset=$dataset"
        echo "# app=$app"
        echo "# threads=$p"
        printf '# command:'
        printf ' %q' "${cmd[@]}"
        echo
    } > "$log"

    local start=$SECONDS
    local pid result=0

    (
        export PARLAY_NUM_THREADS="$p"
        export OMP_NUM_THREADS="$p"
        "${cmd[@]}"
    ) >> "$log" 2>&1 &

    pid=$!

    while kill -0 "$pid" 2>/dev/null; do
        for ((tick=0; tick<HEARTBEAT; tick++)); do
            kill -0 "$pid" 2>/dev/null || break
            sleep 1
        done

        if kill -0 "$pid" 2>/dev/null; then
            echo "    [running] elapsed=$((SECONDS-start))s"
            echo "    [log] $log"
        fi
    done

    wait "$pid" || result=$?

    echo "    [exit] status=$result elapsed=$((SECONDS-start))s"

    if ((result != 0)); then
        return "$result"
    fi

    case "$app" in
        timestamp_cc)
            parse_timestamp \
                "$log" "$p" "$dataset" "$app" \
                cc temporal_cc
            ;;
        timestamp_scc)
            parse_timestamp \
                "$log" "$p" "$dataset" "$app" \
                scc temporal_scc
            ;;
        timestamp_kcoreq)
            parse_kcoreq "$log" "$p" "$dataset" "$app"
            ;;
        interval_it)
            parse_interval_it "$log" "$p" "$dataset" "$app"
            ;;
        interval_cpam)
            parse_interval_cpam "$log" "$p" "$dataset" "$app"
            ;;
    esac
}

# ---------------- SPEEDUP SUMMARY ----------------

make_summary() {
    python3 - "$RAW" "$SUMMARY" <<'PY'
import csv
import sys
from collections import defaultdict

raw, dst = sys.argv[1:]

with open(raw, newline="") as f:
    rows = list(csv.DictReader(f))

groups = defaultdict(dict)

for r in rows:
    if r["status"] != "ok":
        continue

    if not r["seconds"]:
        continue

    key = (
        r["dataset"],
        r["app"],
        r["metric"],
    )

    groups[key][int(r["threads"])] = float(r["seconds"])

with open(dst, "w", newline="") as f:
    writer = csv.writer(f)

    writer.writerow([
        "dataset",
        "app",
        "metric",
        "threads",
        "seconds",
        "speedup_vs_1",
    ])

    for key, values in sorted(groups.items()):
        baseline = values.get(1)

        for p, seconds in sorted(values.items()):
            speedup = (
                baseline / seconds
                if baseline is not None and seconds > 0
                else None
            )

            writer.writerow([
                *key,
                p,
                f"{seconds:.9f}",
                f"{speedup:.6f}" if speedup is not None else "",
            ])

print("\n========== Current Speedup ==========")

for (dataset, app, metric), values in sorted(groups.items()):
    if 1 not in values:
        continue

    p = max(values)
    speedup = values[1] / values[p]

    print(
        f"{dataset:16s} "
        f"{app:18s} "
        f"{metric:8s} "
        f"threads={p:3d} "
        f"speedup={speedup:.2f}x"
    )

print("=====================================\n")
PY
}

# ---------------- MAIN ----------------

total=$(
    ((${#DATASETS[@]} * ${#APPS[@]} * ${#THREADS[@]}))
)

step=0
failures=0

echo "============================================="
echo "Scalability Benchmark"
echo "============================================="
echo "DATASET_DIR = $DATASET_DIR"
echo "BIN_DIR     = $BIN_DIR"
echo "LOG_DIR     = $LOG_DIR"
echo "Datasets    = ${DATASETS[*]}"
echo "Apps        = ${APPS[*]}"
echo "Threads     = ${THREADS[*]}"
echo "Total runs  = $total"
echo "============================================="

for dataset in "${DATASETS[@]}"; do

    for app in "${APPS[@]}"; do

        for p in "${THREADS[@]}"; do

            ((step+=1))

            echo
            echo "============================================="
            echo "[$step/$total]"
            echo "Dataset : $dataset"
            echo "App     : $app"
            echo "Threads : $p"
            echo "============================================="

            if ! run_one "$dataset" "$p" "$app"; then
                ((failures+=1))
                echo "[FAILED] $dataset $app threads=$p"

                case "$app" in
                    interval_*)
                        metrics=(bfs cc kcore)
                        ;;
                    timestamp_kcoreq)
                        metrics=(kcoreq)
                        ;;
                    timestamp_*)
                        metrics=("${app#timestamp_}")
                        ;;
                esac

                log="$LOG_DIR/logs/$app/$(name_of "$dataset")/t${p}.log"

                for metric in "${metrics[@]}"; do
                    record "$dataset" "$p" "$app" \
                        "$metric" "" failed "$log"
                done
            fi

            if (( SLEEP_BETWEEN > 0 )); then
                sleep "$SLEEP_BETWEEN"
            fi

        done

        echo
        echo "[App finished] dataset=$dataset app=$app"
        make_summary

    done

    echo "[Dataset finished] $dataset"

done

make_summary

echo
echo "============================================="
echo "[Done] Scalability benchmark finished"
echo "Failed runs: $failures / $total"
echo "Raw results: $RAW"
echo "Speedups:    $SUMMARY"
echo "============================================="

(( failures == 0 ))
