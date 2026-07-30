#!/bin/sh

x_column='workers'
x_label='Number of Cores'
y_column='avg_runtime'
y_label='Total Runtime (s)'
hue_column='app_name'
h=4
w=6

data_file=csv/baseline4.csv
out_pdf=figures/`basename -s .csv $data_file`.pdf

cmd="python ../series_plotter.py -i $data_file -o $out_pdf -x $x_column -xl
\"$x_label\" -y $y_column -yl \"$y_label\" --hue_column $hue_column
--no-error_bars --x_min=1 --y_min=0.01 --y_max=10 --log_scale_y
--show_all_xticks --title=$net --fig_height=$h --fig_width=$w"

echo "running $cmd"
eval $cmd

pdfcrop $out_pdf $out_pdf.tmp
mv $out_pdf.tmp $out_pdf
