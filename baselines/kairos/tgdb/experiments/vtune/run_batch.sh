#!/bin/bash
shopt -s xpg_echo

nw=24  # number of workers (should be 18 for Intel STG, and 24 for Intel SDP)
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

# NO INDEXING, LEAST RECENT
for app in `./list_all_apps.sh | grep regularedgemap`; do

#  # QUICK HACK, REMOVE THIS:
#  if [[ $app != *"kcore-"* ]]; then
#    echo "XXX: only running k-core apps for now."
#    continue
#  fi

  # /bin/bash style of check
  if [[ $app == *"temporalbfs-"* ]]; then
      echo "XXX: skipping BFS app for now."
      continue
  fi

  # /bin/bash style of check
  if [[ $app == *"kcore-"* ]]; then
      echo "XXX: skipping classic k-core apps for now."
      continue
  fi

  # /bin/bash style of check
  if [[ $app == *"temporalbc-"* ]]; then
      echo "XXX: skipping BC apps for now."
      continue
  fi

  f=/tmp/${mem}-${dataset}-${app}-LR.txt; \
  rm -f $f; \
  touch $f; \
  echo "Running bench, saving results under "$f"..."

  # For all window sizes...
  # XXX: keep this list in sync with data + exp cfg generation scripts.
  # XXX: over 20% most recent edges window
  #for w in 20; do \
  for w in 0.5 1 2 3 4 5 10 20; do \
    # Log output.
    echo "app=${app}" >> $f; \
    echo "window_size=${w}" >> $f; \
    echo "num_workers=${nw}" >> $f; \
    # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
    ./run_bench-${dataset}.sh ${nw} ${w}%_least_recent ${app} 2>> $f 1>&2; \
    echo "------" >> $f; \
  done
done

# HYBRID, LEAST RECENT
for app in `./list_all_apps.sh | grep hybrid`; do

#  # QUICK HACK, REMOVE THIS:
#  if [[ $app != *"kcore-"* ]]; then
#    echo "XXX: only running k-core apps for now."
#    continue
#  fi

  # /bin/bash style of check
  if [[ $app == *"temporalbfs-"* ]]; then
      echo "XXX: skipping BFS app for now."
      continue
  fi

  # /bin/bash style of check
  if [[ $app == *"kcore-"* ]]; then
      echo "XXX: skipping classic k-core apps for now."
      continue
  fi

  # /bin/bash style of check
  if [[ $app == *"temporalbc-"* ]]; then
      echo "XXX: skipping BC apps for now."
      continue
  fi

  f=/tmp/${mem}-${dataset}-${app}-LR.txt; \
  rm -f $f; \
  touch $f; \
  echo "Running bench, saving results under "$f"..."

  # For all window sizes...
  # XXX: keep this list in sync with data + exp cfg generation scripts.
  for w in 0.5 1 2 3 4 5 10 20; do \
    # Log output.
    echo "app=${app}" >> $f; \
    echo "window_size=${w}" >> $f; \
    echo "num_workers=${nw}" >> $f; \
    # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
    ./run_bench-${dataset}.sh ${nw} ${w}%_least_recent ${app} 2>> $f 1>&2; \
    echo "------" >> $f; \
  done
done

## NO INDEXING, MOST RECENT
#for app in `./list_all_apps.sh | grep regularedgemap`; do
#
#  # /bin/bash style of check
#  if [[ $app == *"kcore-"* ]]; then
#      echo "XXX: skipping classic k-core apps for now."
#      continue
#  fi
#
#  f=/tmp/${mem}-${dataset}-${app}-MR.txt; \
#  rm -f $f; \
#  touch $f; \
#  echo "Running bench, saving results under "$f"..."
#
#  # For all window sizes...
#  # XXX: keep this list in sync with data + exp cfg generation scripts.
#  # XXX: over 20% most recent edges window
#  #for w in 20; do \
#  for w in 0.5 1 2 3 4 5 10 20; do \
#    # Log output.
#    echo "app=${app}" >> $f; \
#    echo "window_size=${w}" >> $f; \
#    echo "num_workers=${nw}" >> $f; \
#    # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
#    ./run_bench-${dataset}.sh ${nw} ${w}%_most_recent ${app} 2>> $f 1>&2; \
#    echo "------" >> $f; \
#  done
#done
#
## HYBRID, MOST RECENT
#for app in `./list_all_apps.sh | grep hybrid`; do
#
#  # /bin/bash style of check
#  if [[ $app == *"kcore-"* ]]; then
#      echo "XXX: skipping classic k-core apps for now."
#      continue
#  fi
#
#  f=/tmp/${mem}-${dataset}-${app}-MR.txt; \
#  rm -f $f; \
#  touch $f; \
#  echo "Running bench, saving results under "$f"..."
#
#  # For all window sizes...
#  # XXX: keep this list in sync with data + exp cfg generation scripts.
#  for w in 0.5 1 2 3 4 5 10 20; do \
#    # Log output.
#    echo "app=${app}" >> $f; \
#    echo "window_size=${w}" >> $f; \
#    echo "num_workers=${nw}" >> $f; \
#    # TODO: pass in $mem as arg. Currently manually editing TemporalGraphV2.h
#    ./run_bench-${dataset}.sh ${nw} ${w}%_most_recent ${app} 2>> $f 1>&2; \
#    echo "------" >> $f; \
#  done
#done
