#!/bin/bash
shopt -s xpg_echo

dataset=$1  # e.g., "500Medges", "netflow", "twitter-cache", "copresence"

if [ -z "$dataset" ];
then
  echo "Provide dataset, e.g., one of:"
  ./list_all_datasets.sh
  exit 1
fi

csv_dir=csv-intel_sdp-speedup-30pcsel-2k
mode=hybrid
header_mask=${csv_dir}/speedup-dram*${dataset}*earliest*${mode}*
files_mask=${csv_dir}/speedup-dram*${dataset}*${mode}*
merged_csv=${csv_dir}/merged-speedup-dram-${dataset}-${mode}.csv

head -n 1 ${header_mask} > ${merged_csv}
for f in `ls --color=none ${files_mask}`; do
  tail -n +2 $f >> ${merged_csv}
done

echo "Merged csv saved as \"${merged_csv}\"."
