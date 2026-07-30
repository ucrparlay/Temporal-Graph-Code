#! /bin/bash

# Runs CPU bench enabling/disabling CPU scaling accordingly.

set -euo pipefail

usage() {
    echo "usage: $0 <build/package/bench_program> ..."
}

# http://stackoverflow.com/a/17841619/3187068
join() {
    local IFS=" "
    echo "$*"
}

main() {
    if [[ $# -eq 0 ]]; then
        usage
        return -1
    fi

    # Additional arguments for benchmark.
#    bm_flags=()
#    bm_flags+=('--benchmark_repetitions=10')
#    bm_flags+=('--benchmark_report_aggregates_only=true')
    cmd+=($@)
#    cmd+=(${bm_flags[@]})

#    echo "Disabling CPU scaling..."
#    sudo cpupower frequency-set --governor performance
    echo "Running benchmark..."
    echo ${cmd[@]}
    eval ${cmd[@]}
#    echo "Re-enabling CPU scaling..."
#    sudo cpupower frequency-set --governor powersave
}

main "$@"
