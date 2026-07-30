#!/bin/sh

csv_dir=csv-intel_sdp-5pctsel-cardinality
app=temporal-cardinalityestimatoraccuracy

for d in `./list_all_datasets.sh`; do
  f=cardinality-$d-MR.txt;
  f_base=`basename -s .txt $f`
  log=/tmp/$f

  if [ -f $log ];
  then
    ./log_to_csv.sh $log ${csv_dir}/${f_base}.csv NA NA $d $app;
  else
    echo "Log file \"$log\" does not exist! Skipping."
  fi
  echo ""
done
