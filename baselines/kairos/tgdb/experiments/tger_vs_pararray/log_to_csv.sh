#!/bin/sh

input_log=$1   # tger-query_varying_heap.txt
output_csv=$2  # csv/tger-query_varying_heap.csv

echo "Cleaning $input_log..."

cat $input_log | sed 's/ : PBBS-time: /=/g' \
| awk -F'=' \
'BEGIN { printf "\"window_size\",\"runtime_secs\",\"n_elements\"\n" }
/^window_size/ {window_size=$2}
/^n/ {n_elements=$2}
/^query_time_secs/ {runtime_secs=$2}
/^$/ {
  printf "\"%s\",\"%s\",\"%s\"\n",window_size,runtime_secs,n_elements;
}
END {}' > $output_csv

echo "Saved as $output_csv."
