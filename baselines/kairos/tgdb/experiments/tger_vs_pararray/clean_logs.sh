#!/bin/sh

for f in `ls *txt`; do
  f_base=`basename -s .txt $f`
  ./log_to_csv.sh $f csv/${f_base}.csv
done
