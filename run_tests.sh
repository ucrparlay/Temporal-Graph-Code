#!/bin/bash

set -e # exit on first failure

# run as `./run_tests.sh`          for default (clang)
# run as `./run_tests.sh memcheck` for memcheck (use g++ for to -gdwarfv4)

mkdir -p build
cd build

if [ "$1" == "memcheck" ]
then
    echo "using gcc"
    CC=gcc CXX=g++ cmake ..
else
    echo "using clang"
    CC=clang CXX=clang++ cmake ..
fi

make all -j $(nproc)

if [ "$1" == "memcheck" ]
then
    valgrind --leak-check=full ./tests/run_tests
else
    ./tests/run_tests
fi
