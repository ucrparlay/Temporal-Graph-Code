awk '{deg[$1]++} END {for (u in deg) print u, deg[u]}' /data/phwang/dataset/temporal-reddit-reply1.iv.tsv \
  | sort -k2,2nr \
  | head -100 \
  > temporal-reddit-reply1.top100.outdeg.txt