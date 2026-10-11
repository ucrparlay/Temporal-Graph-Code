#!/usr/bin/env bash

export LD_LIBRARY_PATH="$HOME/miniconda3/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
set -x

echo "===== stackoverflow ====="
env ./build/apps/cover /data3/phwang/tgdb/stackoverflow/sx-stackoverflow.txt.snap.ligra.symmetric 1445288153 1445288153

echo "===== bitcoin ====="
env ./build/apps/cover /data3/phwang/tgdb/bitcoin/bitcoin-temporal.txt.snap.ligra.symmetric 1443868812 1443868812

echo "===== reddit ====="
env ./build/apps/cover /data3/phwang/tgdb/reddit/temporal-reddit-reply.txt.snap.ligra.symmetric 1435744019 1435744019