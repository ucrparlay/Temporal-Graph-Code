#!/bin/sh

# Get log with this:
# CILK_NWORKERS=24 numactl --membind=0 --physcpubind=0-23 ./build/benchmarks/tger_build_simplified 2> /tmp/TGER_build_simplified.txt 1>&2


input_log=$1   # /tmp/TGER_build_simplified.txt
output_csv=$2  # csv-intel_sdp-buildbench/TGER_build_simplified.csv

echo "Cleaning $input_log..."

cat $input_log \
| sed -s 's/runtime : PBBS-time: /runtime=/g' \
| awk -F'=' \
'BEGIN { printf "\"idx_size\",\"window_size\",\"elems_per_leaf\",\"height\",\"balance_factor\",\"runtime\"\n" }
/^idx_size/ {idx_size=$2}
/^elems_per_leaf/ {elems_per_leaf=$2}
/^window_size/ {window_size=$2}
/^height/ {height=$2}
/^balance_factor/ {balance_factor=$2}
/^runtime/ {
  runtime=$2;
  printf "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", idx_size,elems_per_leaf,window_size,height,balance_factor,runtime;
}
END {}' > $output_csv

echo "Saved as $output_csv."
