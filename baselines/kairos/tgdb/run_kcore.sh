#!/usr/bin/env bash

CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/kcore_cover \
  /data3/phwang/tgdb/stackoverflow/sx-stackoverflow.txt.snap.ligra.symmetric  \
  1445288153 \
  1445288153


CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/kcore_cover \
  /data3/phwang/tgdb/bitcoin/bitcoin-temporal.txt.snap.ligra.symmetric \
 1443868812  \
  1443868812  


CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/kcore_cover \
  /data3/phwang/tgdb/reddit/temporal-reddit-reply.txt.snap.ligra.symmetric \
 1435744019   \
  1435744019   