#!/bin/bash

# Run this from experiments/vtune directory
out=latex_table/data.csv
csv_dir=csv-intel_sdp-1pctsel-speedup
apps=`./list_all_apps.sh | grep regularedgemap | sed 's/-regularedgemap//g'`

mem=dram  # pmem
mode=regularedgemap  # hybrid
rec=MR  # LR


header='"app","dataset","w1","w24","speedup""'
echo $header > $out

for a in `echo $apps`; do
  for d in `./list_all_datasets.sh`; do
    f=${csv_dir}/speedup-$mem-$d-$a-$mode-$rec.csv;
    f_base=`basename -s .csv $f`
    tex=/tmp/$f_base.tex

    if [ -f $f ];
    then
      echo "processing $f..."

      # TODO: special case scale up logic for the small datasets / fast apps
#      echo "before scaling:"
      w24=`cat $f | grep '"24"' | cut -d, -f4 | sed 's/"//g'`
      w1=`cat $f | grep '"1"' | cut -d, -f4 | sed 's/"//g'`
#      echo "w1=$w1"
#      echo "w24=$w24"
      speedup=`echo "scale=1; $w1/$w24" | bc`

      # scaling it to 4 decimal digits precision.
      w24=`echo "scale=4; $w24/1" | bc`
      w1=`echo "scale=4; $w1/1" | bc`
#      echo "after scaling:"
#      echo "w1=$w1"
#      echo "w24=$w24"

      # remove all trailing zeros
      w24=`echo $w24 | sed 's/0*$//g;s/\.$//g'`
      w1=`echo $w1 | sed 's/0*$//g;s/\.$//g'`

      # if the number is larger than .0009, then we scale it to 1 decimal digit
      w1=`echo $w1 | awk '{if ($1 > 0.0009) {printf "%.1f", $1} else {print $1}}'`
      w24=`echo $w24 | awk '{if ($1 > 0.0009) {printf "%.1f", $1} else {print $1}}'`

      # remove leading zeros
      w1=`echo $w1 | sed 's/^0*//g'`
      w24=`echo $w24 | sed 's/^0*//g'`

      echo "w1=$w1"
      echo "w24=$w24"
      echo "speedup=$speedup"
      echo "\"$a\",\"$d\",\"$w1\",\"$w24\",\"$speedup\"" >> $out
    else
      echo "file $f does not exist"
    fi
  done
done

echo ""
echo "Done. Saved to $out"
