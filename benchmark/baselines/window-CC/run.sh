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
  --graph_type=timestamp --graph_name=wk_signal \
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


#1 threads
#5.52 s

#20 threads
#0.499298 s