#!/bin/sh

input_log=$1   # logs/baseline4-20runs.log
output_csv=$2  # csv/baseline4-20runs.csv
num_runs=$3    # 20 (get this from the log filename)

echo "Cleaning $input_log..."

python temporal_path_clean_logs.py $input_log $num_runs \
| sed 's/ = /=/g' \
| cut -d' ' -f1-2 \
| awk -F'=' \
'BEGIN { printf "\"workers\",\"edges\",\"vertices\",\"app_name\",\"avg_runtime\"\n" }
/^CILK_NWORKERS/ { split($2,cmd," "); workers=cmd[1]; split(cmd[2],app_path,"-"); app_name=app_path[2];}
/^num_edges/ {edges=$2}
/^num_vertices/ {vertices=$2}
/^avg_/ {
  avg_runtime=$2;
  printf "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", workers,edges,vertices,app_name,avg_runtime;
}
END {}' > $output_csv

echo "Saved as $output_csv."
