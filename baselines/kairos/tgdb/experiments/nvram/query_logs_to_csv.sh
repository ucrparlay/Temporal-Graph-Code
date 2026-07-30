#!/bin/sh

input_log=$1   # logs/poster-query_access_recorder_baseline_knapsack.log
output_csv=$2  # csv/poster-query_access_recorder_baseline_knapsack.csv
num_runs=$3    # 3 (all logs for PSTQuery have 3 runs)

echo "Cleaning $input_log..."

python query_clean_logs.py $input_log $num_runs \
| sed 's/ = /=/g' \
| cut -d' ' -f1,2,5 \
| awk -F'=' \
'BEGIN { printf "\"workers\",\"edges\",\"vertices\",\"input_file\",\"Q1_avg\",\"Q2_avg\",\"Q3_avg\",\"Q4_avg\"\n" }
/^CILK_NWORKERS/ { split($2,cmd," "); workers=cmd[1]; split(cmd[3],input_path,"/");input_file=input_path[4]; }
/^num_edges/ {edges=$2}
/^num_vertices/ {vertices=$2}
/^Q1/ {Q1_avg=$2}
/^Q2/ {Q2_avg=$2}
/^Q3/ {Q3_avg=$2}
/^Q4/ {
  Q4_avg=$2;
  printf "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", workers,edges,vertices,input_file,Q1_avg,Q2_avg,Q3_avg,Q4_avg;
}
END {}' > $output_csv

echo "Saved as $output_csv."
