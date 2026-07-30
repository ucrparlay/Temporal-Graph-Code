#!/bin/bash
shopt -s xpg_echo

# Examples:
#
# On Intel SDP box, using 24 physcores, 1% most recent edges, only indexing
# subset of vertices that our cost model thinks are beneficial to index,
# running "temporalpath-fastest":
#
#   ./experiments/vtune/run_bench-copresence.sh 24 \
#       1%_most_recent temporalpath-fastest-hybrid
#
#
# On Intel STG box, using 18 physcores, 5% least recent edges, without any
# indexing and instead relying on linear scan over CSR ("regularedgemap"),
# running "temporalpath-latestdeparture":
#
#   ./experiments/vtune/run_bench-copresence.sh 24 \
#       5%_least_recent temporalpath-latestdeparture-regularedgemap
#
#
# On my home box, using 16 physcores, 20% most recent edges, only indexing
# subset of vertices, running temporal-pagerank:
#
#   ./experiments/vtune/run_EAT_bench-copresence.sh 16 \
#       20%_most_recent temporalpath-pagerank-hybrid

# Number of physical cores to use
nprocs=$1  # e.g., 18 (Intel STG box) or 24 (Intel SDP box)

# one of the following:
# "0.1%_most_recent"
# "0.5%_most_recent"
# "1%_most_recent"
# "2%_most_recent"
# "3%_most_recent"
# "4%_most_recent"
# "5%_most_recent"
# "10%_most_recent"
# "20%_most_recent"
window_size=$2

# Workload application, suffixed with either "-hybrid" or "-regularedgemap".
# Valid prefix is one of:
#
# "temporalbfs"
# "temporalbc-fastest"
# "temporalbc-shortest"
# "temporalcomponents"
# "temporalkcore"
# "temporalpagerank"
# "temporalpath-earliestarrival"
# "temporalpath-latestdeparture"
# "temporalpath-fastest"
# "temporalpath-shortest"
app=$3

# only for cardinality estimator accuracy experiments
dc=$4  # min_degree_cutoff

bin_dir=../../build
data_dir=/data/tgdb/temporal_nets/delicious
cfg_file=${data_dir}/tgdb_exp_cfg.csv
topvtx_file=${data_dir}/top100vtx_outdeg.txt
dataset=out.delicious_delicious-ti_delicious-ti.snap.ligra

echo ${dataset}

st_cmd="grep ${dataset} ${cfg_file} | grep -w '\"${window_size}\"' | cut -d, -f2 | sed -e 's/\"//g' | cut -d' ' -f3"
et_cmd="grep ${dataset} ${cfg_file} | grep -w '\"${window_size}\"' | cut -d, -f2 | sed -e 's/\"//g' | cut -d' ' -f4"

start_time=`eval ${st_cmd}`
end_time=`eval ${et_cmd}`

# Did we get a valid start time above?
case ${start_time} in
  ''|*[!0-9]*) echo "Could not retrieve start time from ${cfg_file}. Exiting." ; exit 1 ;;
  *) echo "start_time=${start_time}" ;;
esac

# Did we get a valid end time above?
case ${end_time} in
  ''|*[!0-9]*) echo "Could not retrieve end time from ${cfg_file}. Exiting." ; exit 1 ;;
  *) echo "end_time=${end_time}" ;;
esac

# Did we get a valid file with top vertices?
topvtx=`cat $topvtx_file`
regex='^[0-9]+(,[0-9]+)*$'
if [[ ${topvtx} =~ ${regex} ]];
then
  echo "topvtx=${topvtx}\n"
else
  echo "Could not retrieve top vertices from ${topvtx_file}. Exiting."
  exit 1
fi

# Different temporal apps have different args. Let's set them accordingly.
case "${app}" in
  # XXX: cardinality estimator accuracy is not an "temporal graph app" per se.
  *estimator*)
    app_args="${data_dir}/${dataset} ${start_time} ${end_time} ${dc}" ;;
  # Pagerank requires number of iterations.
  *pagerank*)
    app_args="${data_dir}/${dataset}.symmetric 100 ${start_time} ${end_time}" ;;
  # These go over the entire graph.
  *temporalbc*|*components*|*kcore*)
    app_args="${data_dir}/${dataset}.symmetric ${start_time} ${end_time}" ;;
  # SSSP algos require source or target vertex.
  *path*)
    app_args="${data_dir}/${dataset} ${topvtx} ${start_time} ${end_time}" ;;
  # Use symmetrif for BFS as well.
  *bfs*)
    app_args="${data_dir}/${dataset}.symmetric ${topvtx} ${start_time} ${end_time}" ;;
  *) echo "No valid app specified. Exiting." ; exit 1 ;;
esac

echo "Cleaning system caches..."
echo 3 | sudo tee /proc/sys/vm/drop_caches

cmd="CILK_NWORKERS=${nprocs} numactl --membind=0 --physcpubind=0-$((nprocs-1)) ${bin_dir}/apps/${app} ${app_args}"
echo "\nRunning: \n${cmd}"
eval ${cmd}
