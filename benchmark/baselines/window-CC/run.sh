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

#verify
[query_begin] qid=0 ts_start=59 ts_end=1816
[temporal_cc] ts_window=[59,1816] bidirectional=true rounds=1 graph_type=timestamp
[temporal_cc] round=0 components=544750 largest=1325702 iters=5 time_s=0.361941
[temporal_cc] avg_time_s=0.361941 components=544750 largest=1325702 iters=5
[query_end] qid=0 wall_s=0.361985

[query_begin] qid=1 ts_start=60 ts_end=1817
[temporal_cc] ts_window=[60,1817] bidirectional=true rounds=1 graph_type=timestamp
[temporal_cc] round=0 components=543167 largest=1327284 iters=5 time_s=0.308012
[temporal_cc] avg_time_s=0.308012 components=543167 largest=1327284 iters=5
[query_end] qid=1 wall_s=0.308045

[query_begin] qid=2 ts_start=198 ts_end=1955
[temporal_cc] ts_window=[198,1955] bidirectional=true rounds=1 graph_type=timestamp
[temporal_cc] round=0 components=319047 largest=1551469 iters=4 time_s=0.339031
[temporal_cc] avg_time_s=0.339031 components=319047 largest=1551469 iters=4
[query_end] qid=2 wall_s=0.339065

[query_begin] qid=3 ts_start=9 ts_end=1766
[temporal_cc] ts_window=[9,1766] bidirectional=true rounds=1 graph_type=timestamp
[temporal_cc] round=0 components=628596 largest=1241845 iters=5 time_s=0.314332
[temporal_cc] avg_time_s=0.314332 components=628596 largest=1241845 iters=5
[query_end] qid=3 wall_s=0.314365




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


[query_begin] qid=0 ts_start=5566 ts_end=171869
[temporal_scc] ts_window=[5566,171869] bidirectional=false rounds=1 graph_type=timestamp
[temporal_scc] round=0 components=204 largest=783 iters=1 time_s=0.0106411
[temporal_scc] avg_time_s=0.0106411 components=204 largest=783 iters=1
[query_end] qid=0 wall_s=0.0106783

[query_begin] qid=1 ts_start=5671 ts_end=171974
[temporal_scc] ts_window=[5671,171974] bidirectional=false rounds=1 graph_type=timestamp
[temporal_scc] round=0 components=204 largest=783 iters=1 time_s=0.00356728
[temporal_scc] avg_time_s=0.00356728 components=204 largest=783 iters=1
[query_end] qid=1 wall_s=0.00358213

[query_begin] qid=2 ts_start=18760 ts_end=185063
[temporal_scc] ts_window=[18760,185063] bidirectional=false rounds=1 graph_type=timestamp
[temporal_scc] round=0 components=207 largest=780 iters=1 time_s=0.00315595
[temporal_scc] avg_time_s=0.00315595 components=207 largest=780 iters=1
[query_end] qid=2 wall_s=0.00317668

[query_begin] qid=3 ts_start=874 ts_end=167177
[temporal_scc] ts_window=[874,167177] bidirectional=false rounds=1 graph_type=timestamp
[temporal_scc] round=0 components=203 largest=784 iters=1 time_s=0.00268907
[temporal_scc] avg_time_s=0.00268907 components=203 largest=784 iters=1
[query_end] qid=3 wall_s=0.00270388

    ./run_scc \
  --graph_type=timestamp --graph_name=email-eu \
  --input=/data/phwang/dataset/email-eu.bin --format=bin \
  --query_file=/home/phwang/q \
  --rounds=1 --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal

Loading timestamp graph...
[graph_info] graph_name=email-eu graph_type=timestamp n=986 m=332334 load_s=0.0159145
[query_info] num_queries=1 query_file=/home/phwang/q

[query_begin] qid=0 ts_start=0 ts_end=1000000000
[temporal_scc] ts_window=[0,1000000000] bidirectional=false rounds=1 graph_type=timestamp
[temporal_scc] round=0 components=184 largest=803 iters=1 time_s=0.0127709
[temporal_scc] avg_time_s=0.0127709 components=184 largest=803 iters=1
[query_end] qid=0 wall_s=0.0128022