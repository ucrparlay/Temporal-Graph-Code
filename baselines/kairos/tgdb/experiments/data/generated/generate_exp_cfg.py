#!/usr/bin/python

# Packages to install:
#pip3 install cython
#pip3 install crick
#pip3 install dask
#pip3 install pandas
#pip3 install dask[dataframe] --upgrade

# Run from TGDB root folder.
import csv
import pandas as pd
import dask.dataframe as dd

# load edges in SNAP format
snap_file = '/data-nvme_ssd/temporal_nets/generated/500000000edges-1000000vertices.txt'
df = dd.read_csv(
    snap_file,
    delimiter=' ',
    header=None,
    names=['src', 'dst', 'wgt', 'start_time', 'end_time'])
print('Loaded "%s".' % snap_file)

# time quantiles
print('Computing min and max times...')
start_time = df['start_time']
#min_quantiles = [0.01, 0.005, 0.0025, 0.00125, 0.000625]
min_quantiles = [0.02, 0.03, 0.04, 0.05, 0.1]
max_quantiles = [1.0 - x for x in min_quantiles]
max_t = start_time.max().compute()
min_t = start_time.min().compute()

# top vertices
print('Computing top vertices...')
vtx = dd.concat([df['src'], df['dst']])
# TODO: try larger number of vertices.
top_vtx = vtx.value_counts().nlargest(10).compute()
vtxs = ','.join([str(x) for x in list(top_vtx.index)])

# app args config file
out_csv = 'experiments/data/generated/tgdb_exp_cfg-500Medges-even_smaller_slices-part2.csv'
with open(out_csv, 'w') as csv_f:
    writer = csv.DictWriter(
        csv_f, quoting=csv.QUOTE_ALL, fieldnames=['edges_slice', 'app_args'])
    writer.writeheader()
    print('Writing app args to "%s"...' % out_csv)

    ligra_file = snap_file + '.ligra'
    print('Computing time quantiles...')

    for q in min_quantiles:
        q_val = int(start_time.quantile(q, method='tdigest').compute())
        # XXX: Add it as numeric column here instead.
        slice = str(q * 100) + '%_least_recent'
        args = ' '.join([ligra_file, vtxs, str(min_t), str(q_val)])
        row = {'edges_slice': slice, 'app_args': args}
        print(row)
        writer.writerow(row)

    for q in max_quantiles:
        q_val = int(start_time.quantile(q, method='tdigest').compute())
        slice = str((1 - q) * 100) + '%_most_recent'
        args = ' '.join([ligra_file, vtxs, str(q_val), str(max_t)])
        row = {'edges_slice': slice, 'app_args': args}
        print(row)
        writer.writerow(row)

    print('Done!')
