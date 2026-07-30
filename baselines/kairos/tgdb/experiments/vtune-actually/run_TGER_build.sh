#!/bin/bash
shopt -s xpg_echo

CILK_NWORKERS=24 numactl --membind=0 --physcpubind=0-23 ../../build/benchmarks/tger_build_simplified
