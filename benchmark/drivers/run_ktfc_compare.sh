#!/usr/bin/env bash
# Apples-to-apples KTFC vs kcore_k round:
#   - serial (NUM_THREADS=1; override by exporting NUM_THREADS first)
#   - only kcore_k + ktfc (skips bfs/tcd/otcd/kcore_hb)
#   - timestamp graphs only, skipping ones too big for KTFC's fixed arrays
# Usage: bash benchmark/run_ktfc_compare.sh
export SKIP_GRAPHS=bluesky,btc_stream_unweighted,ethereum,ia-online-ads-criteo,ia-online-ads-criteo-attrs,nyc_yellow_taxi,org,pub,rec-amz-Books,rec-amz-Clothing-Shoes-Jewelry,rec-amz-Electronics,ref,soc-bitcoin
export NUM_THREADS=${NUM_THREADS:-1}
export SKIP_ALGOS=bfs,tcd,otcd,kcore_hb
export RUN_GROUPS=timestamp
# This is the dedicated KTFC comparison run, so turn the baseline back on
# (run_benchmarks.sh keeps it OFF by default).
export RUN_KTFC=1
# kcore_k impl: 'auto' = data-driven — the sampling engine engages only on
# windows that actually contain a vertex with degree >= k + slack threshold;
# everything else runs the plain filter loop.
export KCORE_K_IMPL=${KCORE_K_IMPL:-auto}
HERE="$(cd "$(dirname "$0")" && pwd)"
bash "$HERE/run_benchmarks.sh"
# Tidy one-row-per-comparison table: <csv>_ktfc_compare.csv
python3 "$HERE/csv_ktfc_compare.py"
