#!/bin/sh

csv_dir=csv-intel_sdp-30pctsel-2k
apps=`./list_all_apps.sh | grep regularedgemap | sed 's/-regularedgemap//g'`

for mem in dram pmem; do
  for mode in hybrid regularedgemap; do
    for d in `./list_all_datasets.sh`; do
      for a in `echo $apps`; do
        for r in MR LR; do
          f=$mem-$d-$a-$mode-$r.txt;
          f_base=`basename -s .txt $f`
          log=/tmp/$f

          if [ -f $log ];
          then
            ./log_to_csv.sh $log ${csv_dir}/${f_base}.csv $mem $mode $d $a;
#         else
#           echo "Log file \"$log\" does not exist! Skipping."
#           echo ""
          fi
        done
      done
    done
  done
done
