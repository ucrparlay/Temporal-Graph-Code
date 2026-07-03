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