#!/bin/sh

#
# From: https://www.cs.cornell.edu/~arb/data/temporal-reddit-reply/
#
# Reddit reply temporal network. There is a temporal edge form i to j if node i
# commented on a post or comment by node j.
#
#cite:
#@inproceedings{Liu-2019-sampling,
#  title={Sampling methods for counting temporal motifs},
#  author={Paul Liu and Austin R. Benson and Moses Charikar},
#  booktitle={Proceedings of the ACM International Conference on Web Search and Data Mining},
#  year={2019}
#}

d=/data3/phwang/tgdb/reddit
if [ ! -d "$d" ]; then
  mkdir $d
fi

# Working dir.
cd $d

# Uncomment to download:
pip install gdown
gdown https://drive.google.com/uc?id=1JCiDApvzOml1adq1tKUiWe8KsBmqarbM
unzip temporal-reddit-reply.zip
mv temporal-reddit-reply/temporal-reddit-reply.txt .
rm -rf temporal-reddit-reply/

f=$d/temporal-reddit-reply.txt
out=$f.snap

# Uncomment to retrieve top 100 vertices:
echo "Retrieving top 100 vertices (out-degree)..."
outdeg=top100vtx_outdeg.txt
cat $f | cut -d' ' -f1 | sort | uniq -c | sort -nrk 1 | head -n 100 | sort -nk 2 | awk '{print $2}' | paste -s -d, - > $outdeg
echo "Top 100 out-degree vertices saved under $outdeg.\n"
echo "Retrieving top 100 vertices (in-degree)..."
indeg=top100vtx_indeg.txt
cat $f | cut -d' ' -f2 | sort | uniq -c | sort -nrk 1 | head -n 100 | sort -nk 2 | awk '{print $2}' | paste -s -d, - > $indeg
echo "Top 100 in-degree vertices saved under $indeg.\n"

# This dataset doesn't have an end_time. For sake of simplicity,
# We assume each edge lasted 10 units. We also assume unit weight for each
# edge so that we can convert the file to wghTemporalGraph Ligra adjacency
# list format.
# This dataset doesn't have an end_time.
# Generate an interval by sampling the duration from a uniform distribution.

MAX_T=$(awk 'BEGIN{m=0} {if($3>m)m=$3} END{print m}' "$f")

echo "Global max timestamp = $MAX_T"

awk -v MAX_T="$MAX_T" '
BEGIN {
    srand(1)
}
{
    start = $3

    # end uniformly sampled from [start, MAX_T]
    end = start + int(rand() * (MAX_T - start + 1))

    print $1, $2, 1, start, end
}
' "$f" > "$out"

# NOTE: Assumes g:jmftrindade/ligra.git is available locally and util binaries
# are built (cd ligra/utils && make).
/home/phwang/Temporal-Graph-Code/baselines/kairos/kairos-tools/wghTemporalSNAPtoAdj $out $out.ligra  # asymmetric
/home/phwang/Temporal-Graph-Code/baselines/kairos/kairos-tools/wghTemporalSNAPtoAdj -s $out $out.ligra.symmetric

f=$out
o=tgdb_exp_cfg.csv
echo "Writing out TGDB app exp cfg \"$o\"..."
rm $o
touch $o
echo "\"edges_slice\",\"app_args\"" >> $o
#max_v=`datamash -W min 1 min 2 max 1 max 2 < $f | tr -s '\t' '\n' | sort -n | uniq | tail -n 1`
min_v=`datamash -W min 1 min 2 max 1 max 2 < $f | tr -s '\t' '\n' | sort -n | uniq | head -n 1`
max_t=`datamash -W min 4 min 5 max 4 max 5 < $f | tr -s '\t' '\n' | sort -n | uniq | tail -n 1`
min_t=`datamash -W min 4 min 5 max 4 max 5 < $f | tr -s '\t' '\n' | sort -n | uniq | head -n 1`

# FIXME: remove debugging
echo "min_v=$min_v, min_t=$min_t, max_t=$max_t"

#quarter=`echo "($max_t - $min_t) / 4" | bc`
#t25=`echo "$min_t + $quarter" | bc`
#t50=`echo "$min_t + (2 * $quarter)" | bc`
#t75=`echo "$min_t + (3 * $quarter)" | bc`

hundredth=`echo "($max_t - $min_t) / 100" | bc`
# most recent
t80=`echo "$max_t - (20 * $hundredth)" | bc`
t90=`echo "$max_t - (10 * $hundredth)" | bc`
t95=`echo "$max_t - (5 * $hundredth)" | bc`
t96=`echo "$max_t - (4 * $hundredth)" | bc`
t97=`echo "$max_t - (3 * $hundredth)" | bc`
t98=`echo "$max_t - (2 * $hundredth)" | bc`
t99=`echo "$max_t - (1 * $hundredth)" | bc`
t995=`echo "($max_t - (0.5 * $hundredth) / 1)" | bc`
t999=`echo "($max_t - (0.1 * $hundredth) / 1)" | bc`

# least recent
t20=`echo "$min_t + (20 * $hundredth)" | bc`
t10=`echo "$min_t + (10 * $hundredth)" | bc`
t5=`echo "$min_t + (5 * $hundredth)" | bc`
t4=`echo "$min_t + (4 * $hundredth)" | bc`
t3=`echo "$min_t + (3 * $hundredth)" | bc`
t2=`echo "$min_t + (2 * $hundredth)" | bc`
t1=`echo "$min_t + (1 * $hundredth)" | bc`
t05=`echo "($min_t + (0.5 * $hundredth)) / 1" | bc`
t01=`echo "($min_t + (0.1 * $hundredth)) / 1" | bc`

# Use Ligra format now instead of SNAP.
f=$f.ligra
real_f=`realpath $f`
echo "\"all_edges\",\"$real_f $min_v $min_t $max_t\"" >> $o
# most recent
# echo "\"75%_most_recent\",\"$real_f $min_v $t25 $max_t\"" >> $o
# echo "\"50%_most_recent\",\"$real_f $min_v $t50 $max_t\"" >> $o
# echo "\"25%_most_recent\",\"$real_f $min_v $t75 $max_t\"" >> $o
echo "\"20%_most_recent\",\"$real_f $min_v $t80 $max_t\"" >> $o
echo "\"10%_most_recent\",\"$real_f $min_v $t90 $max_t\"" >> $o
echo "\"5%_most_recent\",\"$real_f $min_v $t95 $max_t\"" >> $o
echo "\"4%_most_recent\",\"$real_f $min_v $t96 $max_t\"" >> $o
echo "\"3%_most_recent\",\"$real_f $min_v $t97 $max_t\"" >> $o
echo "\"2%_most_recent\",\"$real_f $min_v $t98 $max_t\"" >> $o
echo "\"1%_most_recent\",\"$real_f $min_v $t99 $max_t\"" >> $o
echo "\"0.5%_most_recent\",\"$real_f $min_v $t995 $max_t\"" >> $o
echo "\"0.1%_most_recent\",\"$real_f $min_v $t999 $max_t\"" >> $o
# least recent
echo "\"0.1%_least_recent\",\"$real_f $min_v $min_t $t01\"" >> $o
echo "\"0.5%_least_recent\",\"$real_f $min_v $min_t $t05\"" >> $o
echo "\"1%_least_recent\",\"$real_f $min_v $min_t $t1\"" >> $o
echo "\"2%_least_recent\",\"$real_f $min_v $min_t $t2\"" >> $o
echo "\"3%_least_recent\",\"$real_f $min_v $min_t $t3\"" >> $o
echo "\"4%_least_recent\",\"$real_f $min_v $min_t $t4\"" >> $o
echo "\"5%_least_recent\",\"$real_f $min_v $min_t $t5\"" >> $o
echo "\"10%_least_recent\",\"$real_f $min_v $min_t $t10\"" >> $o
echo "\"20%_least_recent\",\"$real_f $min_v $min_t $t20\"" >> $o
# echo "\"25%_least_recent\",\"$real_f $min_v $min_t $t25\"" >> $o
# echo "\"50%_least_recent\",\"$real_f $min_v $min_t $t50\"" >> $o
# echo "\"75%_least_recent\",\"$real_f $min_v $min_t $t75\"" >> $o

cd -
