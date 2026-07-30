#!/bin/sh

input_log=$1   # /tmp/copresence-temporalbellmanford-hybrid-MR.txt
output_csv=$2  # csv/dram-copresence-temporalbellmanford-hybrid-MR.csv
mem=$3         # "dram" or "pmem"
mode=$4        # "hybrid", "regularedgemap" (get this from filename)
dataset=$5     # "500Medges", "twitter-cache", "copresence", etc
algo=$6        # "temporalbellmanford", "temporalpagerank", "temporalbfs", etc (get this from filename)

echo "Cleaning $input_log..."

python clean_log.py $input_log $num_runs \
| awk -v mem_v=$mem -v mode_v=$mode -v d_v=$dataset -v algo_v=$algo -F'=' \
'BEGIN { printf "\"workers\",\"window_size\",\"idx_build\",\"avg_runtime\",\"mem\",\"mode\",\"dataset\",\"algo\",\"hist_nbins\",\"min_degree_cutoff\",\"card_error_50th\",\"card_error_95th\",\"card_error_99th\",\"abs_card_error_50th\",\"abs_card_error_95th\",\"abs_card_error_99th\",\"n_card_FN\",\"n_card_FP\",\"n_card_TN\",\"n_card_TP\",\"n_indexed\",\"n_all_access\",\"n_idx_eligible\",\"n_idx_accessed\"\n" }
/^window_size/ {window_size=$2}
/^num_workers/ {workers=$2}
/^idx_build/ {idx_build=$2}
/^min_degree_cutoff/ {min_degree_cutoff=$2}
/^hist_nbins/ {hist_nbins=$2}
/^card_error_50th/ {card50th=$2}
/^card_error_95th/ {card95th=$2}
/^card_error_99th/ {card99th=$2}
/^abs_card_error_50th/ {abscard50th=$2}
/^abs_card_error_95th/ {abscard95th=$2}
/^abs_card_error_99th/ {abscard99th=$2}
/^n_card_false_neg/ {ncardFN=$2}
/^n_card_false_pos/ {ncardFP=$2}
/^n_card_true_neg/ {ncardTN=$2}
/^n_card_true_pos/ {ncardTP=$2}
/^n_indexed/ {nIndexed=$2}

/^n_all_access/ {nAllAccess=$2}
/^n_idx_eligible/ {nIdxEligible=$2}
/^n_idx_accessed/ {nIdxAccessed=$2}
/^avg_/ {
  avg_runtime=$2;
  printf "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", workers,window_size,idx_build,avg_runtime,mem_v,mode_v,d_v,algo_v,hist_nbins,min_degree_cutoff,card50th,card95th,card99th,abscard50th,abscard95th,abscard99th,ncardFN,ncardFP,ncardTN,ncardTP,nIndexed,nAllAccess,nIdxEligible,nIdxAccessed;
}
END {}' > $output_csv

echo "Saved as $output_csv."
