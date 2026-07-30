#!/bin/sh

x_column='num_items'
x_label='Number of Items'
y_column='total_runtime'
y_label='Runtime (s)'
hue_column='budget'
title=
h=2.5
w=4.5


for budget in 1-8 16-128; do
  data_file=manual_csv/poster-knapsack-${budget}.csv
  out_pdf=figures/`basename -s .csv $data_file`.pdf

  cmd="python ../series_plotter.py -i $data_file -o $out_pdf -x $x_column -xl
  \"$x_label\" -y $y_column -yl \"$y_label\" --hue_column $hue_column
  --no-error_bars --x_min=100 --y_min=0.01 --y_max=1000 --log_scale_x --log_scale_y
  --show_all_xticks --title=$net --fig_height=$h --fig_width=$w"

  echo "running $cmd"
  eval $cmd

  pdfcrop $out_pdf $out_pdf.tmp
  mv $out_pdf.tmp $out_pdf
done
