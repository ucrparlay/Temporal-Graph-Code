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

#1 threads
#5.52 s

#20 threads
#0.499298 s