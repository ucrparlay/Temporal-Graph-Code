ulimit -s unlimited
export PARLAY_NUM_THREADS=1
export OMP_NUM_THREADS=1
export MKL_NUM_THREADS=1
export OPENBLAS_NUM_THREADS=1
export NUMEXPR_NUM_THREADS=1

export PARLAY_NUM_THREADS=32
export OMP_NUM_THREADS=32
export MKL_NUM_THREADS=32
export OPENBLAS_NUM_THREADS=32
export NUMEXPR_NUM_THREADS=32


export PARLAY_NUM_THREADS=48
export OMP_NUM_THREADS=48
export MKL_NUM_THREADS=48
export OPENBLAS_NUM_THREADS=48
export NUMEXPR_NUM_THREADS=48
#ct

./convert_to_bin \
  /data/phwang/dataset/ct \
  /data/phwang/dataset/ct.bin \
  /data/phwang/dataset/ct.query


./run_cc \
  --graph_type=timestamp --graph_name=ct \
  --input=/data/phwang/dataset/ct.bin --format=bin \
  --query_file=/data/phwang/dataset/ct.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal

#fb

./convert_to_bin \
  /data/phwang/dataset/fb \
  /data/phwang/dataset/fb.bin \
  /data/phwang/dataset/fb.query


  ./run_cc \
  --graph_type=timestamp --graph_name=fb \
  --input=/data/phwang/dataset/fb.bin --format=bin \
  --query_file=/data/phwang/dataset/fb.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal

#yt
./convert_to_bin \
  /data/phwang/dataset/yt \
  /data/phwang/dataset/yt.bin \
  /data/phwang/dataset/yt.query


  ./run_cc \
  --graph_type=timestamp --graph_name=yt \
  --input=/data/phwang/dataset/yt.bin --format=bin \
  --query_file=/data/phwang/dataset/yt.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal
  #wk

./run_cc \
  --graph_type=timestamp --graph_name=wk_signal \
  --input=/data/phwang/dataset/wk_signal.bin --format=bin \
  --query_file=/home/phwang/Temporal-Graph-Code/benchmark/baselines/window-CC/wk_query_0.8.txt \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal


#sx-stackoverflow


mv graph.txt /data3/phwang/dataset/sx-stackoverflow
./convert_to_bin \
  /data3/phwang/dataset/sx-stackoverflow \
  /data3/phwang/dataset/sx-stackoverflow.bin \
  /data3/phwang/dataset/sx-stackoverflow.query

./run_cc \
  --graph_type=timestamp --graph_name=sx-stackoverflow \
  --input=/data3/phwang/dataset/sx-stackoverflow.bin --format=bin \
  --query_file=/data3/phwang/dataset/sx-stackoverflow.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal



#grpah500-23
mv graph.txt /data3/phwang/dataset/graph500-23
./convert_to_bin \
  /data3/phwang/dataset/graph500-23 \
  /data3/phwang/dataset/graph500-23.bin \
  /data3/phwang/dataset/graph500-23.query

  ./run_cc \
  --graph_type=timestamp --graph_name=graph500-23 \
  --input=/data3/phwang/dataset/graph500-23.bin --format=bin \
  --query_file=/data3/phwang/dataset/graph500-23.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal

#dblp_coauthor
cp graph.txt /data3/phwang/dataset/dblp_coauthor 

./convert_to_bin \
  /data3/phwang/dataset/dblp_coauthor \
  /data3/phwang/dataset/dblp_coauthor.bin \
  /data3/phwang/dataset/dblp_coauthor.query

 ./run_cc \
  --graph_type=timestamp --graph_name=dblp_coauthor  \
  --input=/data3/phwang/dataset/dblp_coauthor.bin --format=bin \
  --query_file=/data3/phwang/dataset/dblp_coauthor.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal



./convert_to_bin_direct \
  /data/phwang/dataset/bitcoin \
  /data/phwang/dataset/bitcoin.bin \
  /data/phwang/dataset/bitcoin.query

./run_scc \
  --graph_type=timestamp --graph_name=bitcoin  \
  --input=/data/phwang/dataset/bitcoin.bin --format=bin \
  --query_file=/data/phwang/dataset/bitcoin.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal


./convert_to_bin_direct \
  /data/phwang/dataset/dblp-cite \
  /data/phwang/dataset/dblp-cite.bin \
  /data/phwang/dataset/dblp-cite.query

  ./run_scc \
  --graph_type=timestamp --graph_name=dblp-cite  \
  --input=/data/phwang/dataset/dblp-cite.bin --format=bin \
  --query_file=/data/phwang/dataset/dblp-cite.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal


./convert_to_bin_direct  \
  /data/phwang/dataset/CollegeMsg \
  /data/phwang/dataset/CollegeMsg.bin \
  /data/phwang/dataset/CollegeMsg.query


  ./run_scc \
  --graph_type=timestamp --graph_name=CollegeMsg  \
  --input=/data/phwang/dataset/CollegeMsg.bin --format=bin \
  --query_file=/data/phwang/dataset/CollegeMsg.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal


./convert_to_bin_direct \
  /data/phwang/dataset/email \
  /data/phwang/dataset/email-eu.bin \
  /data/phwang/dataset/email-eu.query


./run_scc \
  --graph_type=timestamp --graph_name=email-eu \
  --input=/data/phwang/dataset/email-eu.bin --format=bin \
  --query_file=/data/phwang/dataset/email-eu.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal

./convert_to_bin_direct \
  /data/phwang/dataset/flickr \
  /data/phwang/dataset/flickr.bin \
  /data/phwang/dataset/flickr.query


  ./run_scc \
  --graph_type=timestamp --graph_name=flickr  \
  --input=/data/phwang/dataset/flickr.bin --format=bin \
  --query_file=/data/phwang/dataset/flickr.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal


./convert_to_bin_direct \
  /data/phwang/dataset/am \
  /data/phwang/dataset/am.bin \
  /data/phwang/dataset/am.query



./run_scc \
  --graph_type=timestamp --graph_name=am  \
  --input=/data/phwang/dataset/am.bin --format=bin \
  --query_file=/data/phwang/dataset/am.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal


  #sx-stackoverflow.txt

 ./convert_to_month /data/phwang/dataset/sx-stackoverflow.txt /data/phwang/dataset/sx-stackoverflow


./convert_to_bin_direct \
  /data/phwang/dataset/sx-stackoverflow \
  /data/phwang/dataset/sx-stackoverflow.bin \
  /data/phwang/dataset/sx-stackoverflow.query


./run_scc \
  --graph_type=timestamp --graph_name=sx-stackoverflow  \
  --input=/data/phwang/dataset/sx-stackoverflow.bin --format=bin \
  --query_file=/data/phwang/dataset/sx-stackoverflow.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 




#bluesky

 ./bin2timestamp bluesky.bin  bluesky

   ./convert_to_month bluesky /data3/phwang/dataset/bluesky


   ./convert_to_bin_direct \
  /data3/phwang/dataset/bluesky \
  /data3/phwang/dataset/bluesky.bin \
  /data3/phwang/dataset/bluesky.query

./run_scc \
  --graph_type=timestamp --graph_name=bluesky \
  --input=/data3/phwang/dataset/bluesky.bin --format=bin \
  --query_file=/data3/phwang/dataset/bluesky.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal            



#ethereum

   ./bin2timestamp ethereum.bin  ethereum.txt

./convert_to_month ethereum.txt /data3/phwang/dataset/ethereum


  ./convert_to_bin_direct \
  /data3/phwang/dataset/ethereum\
  /data3/phwang/dataset/ethereum.bin \
  /data3/phwang/dataset/ethereum.query

./run_scc \
  --graph_type=timestamp --graph_name=ethereum \
  --input=/data3/phwang/dataset/ethereum.bin --format=bin \
  --query_file=/data3/phwang/dataset/ethereum.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal     


  #soc-bitcoin

   ./bin2timestamp soc-bitcoin.bin  soc-bitcoin.txt

      ./convert_to_month soc-bitcoin.txt /data3/phwang/dataset/soc-bitcoin


  ./convert_to_bin_direct \
  /data3/phwang/dataset/soc-bitcoin \
  /data3/phwang/dataset/soc-bitcoin.bin \
  /data3/phwang/dataset/soc-bitcoin.query

./run_scc \
  --graph_type=timestamp --graph_name=soc-bitcoin \
  --input=/data3/phwang/dataset/soc-bitcoin.bin --format=bin \
  --query_file=/data3/phwang/dataset/soc-bitcoin.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal     

  #btc_stream_unweighted

./bin2timestamp btc_stream_unweighted.bin  btc_stream_unweighted.txt

  ./convert_to_month btc_stream_unweighted.txt /data3/phwang/dataset/btc_stream_unweighted

    ./convert_to_bin_direct \
  /data3/phwang/dataset/btc_stream_unweighted \
  /data3/phwang/dataset/btc_stream_unweighted.bin \
  /data3/phwang/dataset/btc_stream_unweighted.query


  ./run_scc \
  --graph_type=timestamp --graph_name=btc_stream_unweighted \
  --input=/data3/phwang/dataset/btc_stream_unweighted.bin --format=bin \
  --query_file=/data3/phwang/dataset/btc_stream_unweighted.query \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal     