SOURCES=$(tr '\n' ' ' < /data3/phwang/tgdb/top100vtx_outdeg.txt)

#CILK_NWORKERS=1 OMP_NUM_THREADS=1 \
#./build/apps/temporalbfs-regularedgemap \
#  /data3/phwang/tgdb/sx-stackoverflow.txt.snap.ligra \
#  "$SOURCES" \
#  1456074910 \
#  1457273438
  
CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
./build/apps/temporalbfs-hybrid \
  /data3/phwang/tgdb/sx-stackoverflow.txt.snap.ligra \
  "$SOURCES" \
  1445280659 \
  1457273438

#CILK_NWORKERS=48 OMP_NUM_THREADS=48 \
#./build/apps/temporalbfs-hybrid \
#  /data3/phwang/tgdb/sx-stackoverflow.txt.snap.ligra \
#  "$SOURCES" \
#  1456074910 \
#  1457273438

