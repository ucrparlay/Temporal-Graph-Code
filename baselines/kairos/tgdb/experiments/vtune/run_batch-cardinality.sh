#!/bin/bash
shopt -s xpg_echo

nw=24  # number of workers (should be 18 for Intel STG, and 24 for Intel SDP)
dataset=$1  # e.g., "500Medges", "netflow", "twitter-cache", "copresence"

if [ -z "$dataset" ];
then
  echo "Provide dataset, e.g., one of:"
  ./list_all_datasets.sh
  exit 1
fi

app=temporal-cardinalityestimatoraccuracy
f=/tmp/cardinality-${dataset}-MR.txt; \
rm -f $f; \
touch $f; \
echo "Running bench, saving results under "$f"..."

# For all window sizes...
# XXX: keep this list in sync with data + exp cfg generation scripts.
# XXX: over 20% most recent edges window
#for w in 20; do \
for w in 0.5 1 2 3 4 5 10 20; do \
  # vary min_degree_cutoff
  for dc in 1024 2048 4096 8192; do \
    # Log output.
    echo "app=${app}" >> $f; \
    echo "window_size=${w}" >> $f; \
    echo "num_workers=${nw}" >> $f; \
    # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
    ./run_bench-${dataset}.sh ${nw} ${w}%_most_recent ${app} ${dc} 2>> $f 1>&2; \
    echo "------" >> $f; \
  done
done
