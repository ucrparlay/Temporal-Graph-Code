#! /bin/bash

# Runs all tests.

set -euo pipefail

usage() {
    echo "usage: $0"
}

main() {
    if [[ $# -ne 0 ]]; then
        usage
        return -1
    fi

    tests_dir='build/tests'
    test_mask='*_test'

    num_tests=`ls $tests_dir/$test_mask | wc -l`

    if [[ $num_tests -eq 0 ]]; then
        echo "No tests found under $tests_dir"
        return -1
    fi

    for t in $tests_dir/$test_mask; do
        echo "=> Running test \"$t...\""
        ./$t
        echo ""
    done

    echo "Done."
}

main "$@"
