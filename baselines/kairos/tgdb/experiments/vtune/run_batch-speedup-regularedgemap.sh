#!/bin/bash
shopt -s xpg_echo

#nw=24  # number of workers (should be 18 for Intel STG, and 24 for Intel SDP)
dataset=$1  # e.g., "500Medges", "netflow", "twitter-cache", "copresence"
mem=$2  # "pmem" or "dram"

if [ -z "$dataset" ];
then
  echo "Provide dataset, e.g., one of:"
  ./list_all_datasets.sh
  exit 1
fi

if [ -z "$mem" ];
then
  echo "Provide memory config mode, e.g., \"dram\" or \"pmem\"."
  exit 1
fi

## NO INDEXING, LEAST RECENT
for app in `./list_all_apps.sh | grep regularedgemap`; do

  # /bin/bash style of check
  if [[ $app != *"temporalpath-"* ]]; then
      echo "XXX: skipping $app. Only running temporalpath apps now."
      continue
  fi

#  # /bin/bash style of check
#  if [[ $app == *"temporalbc-"* ]]; then
#      echo "XXX: skipping centrality apps."
#      continue
#  fi

  # /bin/bash style of check
  if [[ $app == *"succeeds"* ]]; then
      echo "XXX: skippingi 'succeeds' variation."
      continue
  fi

  f=/tmp/speedup-${mem}-${dataset}-${app}-LR.txt; \
  rm -f $f; \
  touch $f; \
  echo "Running bench, saving results under "$f"..."

  # 2% window size is the fastest
  # XXX: keep this list in sync with data + exp cfg generation scripts.
  for w in 2; do \
    for nw in 24 1; do \
    #for nw in 1 2 4 8 16 24; do \
      # Log output: max workers
      echo "app=${app}" >> $f; \
      echo "window_size=${w}" >> $f; \
      echo "num_workers=${nw}" >> $f; \
      # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
      ./run_bench-${dataset}.sh ${nw} ${w}%_least_recent ${app} 2>> $f 1>&2; \
      echo "------" >> $f; \
    done
  done
done

