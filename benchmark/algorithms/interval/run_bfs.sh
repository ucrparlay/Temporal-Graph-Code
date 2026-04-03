export PARLAY_NUM_THREADS=32
export OMP_NUM_THREADS=32
export MKL_NUM_THREADS=32
export OPENBLAS_NUM_THREADS=32
export NUMEXPR_NUM_THREADS=32

inputs=(
  "/data/phwang/dataset/wikipedia.iv.tsv"
 #"/data/phwang/dataset/sx-stackoverflow0.1.iv.tsv"
)

ts_starts=(
  "1300000000"
 # "1350000000"
)

sources=(
  "171"
 # "22656 "
)

rounds=3
bidirectional=true
graph_type="interval"
format="iv_tsv"

run_common_args() {
  local input="$1"
  local ts_start="$2"
  local ts_end="$3"
  local source="$4"

  echo \
    --graph_type="$graph_type" \
    --input="$input" \
    --format="$format" \
    --ts_start="$ts_start" \
    --ts_end="$ts_end" \
    --source="$source" \
    --rounds="$rounds" \
    --bidirectional="$bidirectional"
}

n=${#inputs[@]}
for ((i=0; i<n; i++)); do
  input="${inputs[$i]}"
  ts_start="${ts_starts[$i]}"
  ts_end="${ts_start}"
  source="${sources[$i]}"

  ./interval_bfs $(run_common_args "$input" "$ts_start" "$ts_end" "$source")
  ./interval_bfs $(run_common_args "$input" "$ts_start" "$ts_end" "$source") \
    --temporal_bfs_use_streaming_hybrid=true
  ./static_bfs  $(run_common_args "$input" "$ts_start" "$ts_end" "$source")
  ./static_bfs  $(run_common_args "$input" "$ts_start" "$ts_end" "$source") \
    --temporal_bfs_use_streaming=true
done