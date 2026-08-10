SOURCES=$(tr '\n' ' ' < /data3/phwang/tgdb/stackoverflow/top100vtx_outdeg.txt)

#CILK_NWORKERS=1 OMP_NUM_THREADS=1 \
#./build/apps/temporalbfs-regularedgemap \
#  /data3/phwang/tgdb/sx-stackoverflow.txt.snap.ligra \
#  "$SOURCES" \
#  1456074910 \
#  1457273438
  
#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/temporalbfs-hybrid \
#  /data3/phwang/tgdb/sx-stackoverflow.txt.snap.ligra \
#  "$SOURCES" \
#  1445280659 \
#  1457273438

CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/bfs_cover \
  /data3/phwang/tgdb/stackoverflow/sx-stackoverflow.txt.snap.ligra.symmetric  \
  "$SOURCES" \
  1445288153 \
  1445288153 


#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/cc_cover \
 # /data3/phwang/tgdb/stackoverflow/sx-stackoverflow.txt.snap.ligra.symmetric  \
 # 1445288153 \
 # 1445288153

#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/kcore_cover \
##  /data3/phwang/tgdb/stackoverflow/sx-stackoverflow.txt.snap.ligra.symmetric  \
 # 1445288153 \
 # 1445288153

SOURCES=$(tr '\n' ' ' < /data3/phwang/tgdb/bitcoin/top100vtx_outdeg.txt)

CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/bfs_cover \
  /data3/phwang/tgdb/bitcoin/bitcoin-temporal.txt.snap.ligra.symmetric \
  "$SOURCES" \
 1443868812  \
  1443868812  

#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/cc_cover \
#  /data3/phwang/tgdb/bitcoin/bitcoin-temporal.txt.snap.ligra.symmetric \
# 1443868812  \
 # 1443868812  
#  CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/kcore_cover \
#  /data3/phwang/tgdb/bitcoin/bitcoin-temporal.txt.snap.ligra.symmetric \
# 1443868812  \
#  1443868812  

SOURCES=$(tr '\n' ' ' < /data3/phwang/tgdb/reddit/top100vtx_outdeg.txt)

CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/bfs_cover \
  /data3/phwang/tgdb/reddit/temporal-reddit-reply.txt.snap.ligra.symmetric \
  "$SOURCES" \
 1435744019   \
  1435744019   



#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/cc_cover \
#  /data3/phwang/tgdb/reddit/temporal-reddit-reply.txt.snap.ligra.symmetric \
# 1435744019   \
#  1435744019   

#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/kcore_cover \
#  /data3/phwang/tgdb/reddit/temporal-reddit-reply.txt.snap.ligra.symmetric \
# 1435744019   \
#  1435744019   


#SOURCES=$(tr '\n' ' ' < /data3/phwang/tgdb/transportation/top100vtx_outdeg.txt)


#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/bfs_cover \
#  /data3/phwang/tgdb/transportation/all-network_temporal.txt.snap.ligra.symmetric \
#  "$SOURCES" \
# 1505097567   \
#  1505097567   



#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/cc_cover \
#  /data3/phwang/tgdb/transportation/all-network_temporal.txt.snap.ligra.symmetric \
# 1505097567   \
# 1505097567   

#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/kcore_cover \
#  /data3/phwang/tgdb/transportation/all-network_temporal.txt.snap.ligra.symmetric \
# 1505097567   \
#  1505097567   
