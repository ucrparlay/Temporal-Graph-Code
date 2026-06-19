#!/usr/bin/env bash
# Timing probe: 2 timestamp graphs (copresence-Thiers13, flight_opensky) and
# 2 interval graphs (australia-oceania, central-america), kcore_k (+ktfc on
# the timestamp ones) only, serial. Use it to estimate the full-sweep runtime.
# Usage: time bash benchmark/run_probe4.sh
export SKIP_GRAPHS=bluesky,btc_stream_unweighted,ethereum,ia-online-ads-criteo,ia-online-ads-criteo-attrs,linux,llvm,nyc_yellow_taxi,org,pub,rec-amazon-ratings,rec-amz-Books,rec-amz-CDs-and-Vinyl,rec-amz-Cell-Phones-and-Acc,rec-amz-Clothing-Shoes-Jewelry,rec-amz-Electronics,rec-amz-Home-and-Kitchen,rec-amz-Movies-and-TV,rec-amz-Sports-and-Outdoors,ref,soc-bitcoin,soc-flickr-growth,soc-youtube-growth,sx-stackoverflow,ven,africa,asia,europe,north-america,planet,south-america,wikipedia
export NUM_THREADS=${NUM_THREADS:-1}
export SKIP_ALGOS=bfs,tcd,otcd,kcore_hb
export RUN_GROUPS=timestamp,interval
exec bash "$(cd "$(dirname "$0")" && pwd)/run_benchmarks.sh"
