#!/bin/sh
x_column='query'
x_label='Query'
y_column='runtime'
y_label='Runtime (s)'
hue_column='config'
title='Query Runtime (100M Edges)'
h=2.75
w=5

data_file=manual_csv/poster-query_perf-100M.csv
out_pdf=figures/`basename -s .csv $data_file`.pdf

cmd="python ../bar_plotter.py -i $data_file -o $out_pdf -x $x_column -xl
\"$x_label\" -y $y_column --hue_colum $hue_column --legend_ncol=2
--legend_bbox_up=1 --legend_bbox_left=0 --fig_width=$w
--fig_height=$h --title=\"$title\" --y_min=0.001 --y_max=200"

echo "running $cmd"
eval $cmd

pdfcrop $out_pdf $out_pdf.tmp
mv $out_pdf.tmp $out_pdf
