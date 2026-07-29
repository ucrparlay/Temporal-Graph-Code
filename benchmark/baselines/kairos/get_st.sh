cut -f3 /data/phwang/dataset/bitcoin-temporal1.iv.tsv | sort -n > /tmp/st.sorted

N=$(wc -l < /tmp/st.sorted)
IDX=$(( (N * 95 + 99) / 100 ))

TA=$(sed -n "${IDX}p" /tmp/st.sorted)
TB=$(tail -n 1 /tmp/st.sorted)

echo "E=$N"
echo "ta_95_percentile=$TA"
echo "tb_max=$TB"

#sx-stackoverflow     
#E=63497050
#ta_95_percentile=1449870285
#ta_995_percentile=1456618568
#tb_max=1457273428


#bitcoin-temporal
#E=113100979
#ta_95_percentile=1453094560
#tb_max=1455033957

#temporal-reddit-reply
#E=646044687
#ta_95_percentile=1389818171
#tb_max=1451606059