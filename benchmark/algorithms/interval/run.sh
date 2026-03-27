export PARLAY_NUM_THREADS=32
export OMP_NUM_THREADS=32
export MKL_NUM_THREADS=32
export OPENBLAS_NUM_THREADS=32
export NUMEXPR_NUM_THREADS=32

./interval_bfs   --graph_type=interval   --input=../../dataset/wikipedia.iv.tsv   --format=iv_tsv   --ts_start=??   --ts_end=??   --source=171   --rounds=3   --bidirectional=true