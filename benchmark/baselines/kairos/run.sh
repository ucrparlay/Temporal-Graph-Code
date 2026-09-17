#cmake .. -DCMAKE_CXX_FLAGS="-O3 -g -march=native"
export PARLAY_NUM_THREADS=1
export OMP_NUM_THREADS=1
export MKL_NUM_THREADS=1
export OPENBLAS_NUM_THREADS=1
export NUMEXPR_NUM_THREADS=1

export PARLAY_NUM_THREADS=48
export OMP_NUM_THREADS=48
export MKL_NUM_THREADS=48
export OPENBLAS_NUM_THREADS=48
export NUMEXPR_NUM_THREADS=48

#  1445280659 

#  1456074910 

 ./run \
   --graph_type=timestamp --graph_name=sx-stackoverflow \
   --input=/data3/phwang/tgdb/sx-stackoverflow.txt --format=txt \
   --ts_start=1445280659  --ts_end=1457273438 \
   --sources_file=/data3/phwang/tgdb/sources.txt \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=false
#interval
    ./run \
   --graph_type=interval --graph_name=sx-stackoverflow \
   --input=/data3/phwang/tgdb/stackoverflow/sx-stackoverflow.iv.tsv  --format=iv_tsv \
   --ts_start=1445288153  --ts_end=1445288153 \
   --sources_file=/data3/phwang/tgdb/stackoverflow/source.txt   \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=true --modes=static --interval_container=interval_tree

 ./run \
   --graph_type=interval --graph_name=bitcoin-temporal1 \
   --input=/data/phwang/dataset/bitcoin-temporal1.iv.tsv --format=iv_tsv \
   --ts_start=1453094560 --ts_end=1453094560 \
   --sources_file=/home/phwang/Temporal-Graph-Code/benchmark/baselines/kairos/bitcoin-temporal1.top100.outdeg.txt \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=true


   #interval
    ./run \
   --graph_type=interval --graph_name=bitcoin \
   --input=/data3/phwang/tgdb/bitcoin/bitcoin.iv.tsv  --format=iv_tsv \
   --ts_start=1443868812  --ts_end=1443868812  \
   --sources_file=/data3/phwang/tgdb/bitcoin/source.txt   \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=true --interval_container=interval_tree


 ./run \
   --graph_type=interval --graph_name=temporal-reddit-reply1 \
   --input=/data/phwang/dataset/temporal-reddit-reply1.iv.tsv --format=iv_tsv \
   --ts_start=1389818171 --ts_end=1389818171 \
   --sources_file=/home/phwang/Temporal-Graph-Code/benchmark/baselines/kairos/temporal-reddit-reply1.top100.outdeg.txt \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=true

 #interval
    ./run \
   --graph_type=interval --graph_name=reddit \
   --input=/data3/phwang/tgdb/reddit/reddit.iv.tsv  --format=iv_tsv \
   --ts_start=1435744019   --ts_end=1435744019  \
   --sources_file=/data3/phwang/tgdb/reddit/source.txt   \
   --num_sources=100 \
   --rounds=3 --warmup_rounds=1 --bidirectional=true --modes=static --interval_container=interval_tree

  
#sx-stackoverflow

#[extract] n=6024271 m=9095207 extract_s=0.0992966

#bfs   t1_time_s=95.4022  t24_time_s=3.8437(3.77751)   reached=1157668                                     1.88132
#cc    t1_time_s=9.67441  t24_time_s=0.469799(0.434356) components=4623345 largest=1385451 iters=5          0.27849
#kcore t1_time_s=3.07046  t24_time_s=0.138433(0.129859) largest_core=47                                     0.08760

#kairos bfs   t1_time_s=0.8    t24_time_s=0.2
#kairos cc    t1_time_s=1.85   t24_time_s=0.11
#kairos kcore t1_time_s=2.2    t24_time_s=0.4


#bitcoin-temporal

#[extract] n=48098591 m=12839394 extract_s=0.233091

#bfs   t1_time_s=93.671   t24_time_s=4.58902 reached=2179796                                      2.73312
#cc    t1_time_s=129.365  t24_time_s=5.21911 components=39451282 largest=6127547 iters=20.        2.24105
#kcore t1_time_s=14.7639  t24_time_s=0.954505 largest_core=62                                     0.907148

#kairos bfs   t1_time_s=8.5    t24_time_s=1.5
#kairos cc    t1_time_s=5.65   t24_time_s=0.59
#kairos kcore t1_time_s=13.7   t24_time_s=1.22




#temporal-reddit-reply

#[extract] n=11742778 m=404490979 extract_s=5.88387

#bfs   t1_time_s=1570.05  t24_time_s=62.2975    reached=5759292                                   24.4742 
#cc    t1_time_s=222.813  t24_time_s=6.90591    components=4568489 largest=7121564  iters=11      2.3184
#kcore t1_time_s=69.9982  t24_time_s=2.55411    largest_core=551                                  2.1808 

#kairos bfs   t1_time_s=1.9    t24_time_s=0.4
#kairos cc    t1_time_s=3.99   t24_time_s=0.2
#kairos kcore t1_time_s=32.4   t24_time_s=4.2sx-stackoverflow1.top100.outdeg.txt