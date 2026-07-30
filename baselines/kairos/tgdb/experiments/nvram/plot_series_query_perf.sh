#!/bin/sh

x_column='edges'
x_label='Graph Edges'
y_label='Runtime (s)'
hue_column='config'
h=2.75
w=5

for query in Q1 Q2 Q3 Q4; do
  data_file=manual_csv/poster-query_perf.csv
  out_pdf=figures/`basename -s .csv $data_file`-${query}.pdf

  cmd="python ../series_plotter.py -i $data_file -o $out_pdf -x $x_column -xl
  \"$x_label\" -y ${query}_avg -yl \"$y_label\" --hue_column $hue_column
  --no-error_bars --legend_bbox_left=0.001 --legend_bbox_up=1 --legend_ncol=2
  --x_min=100000 --y_min=0.001 --y_max=150 --log_scale_x  --title=$query
  --fig_height=$h --fig_width=$w --markers v ^ o s +"

  echo "running $cmd"
  eval $cmd

  pdfcrop $out_pdf $out_pdf.tmp
  mv $out_pdf.tmp $out_pdf
done
