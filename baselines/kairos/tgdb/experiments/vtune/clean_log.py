#!/bin/bash/python
import sys

# e.g.,
# python temporal_path_clean_logs.py /tmp/dram-100Medges-temporalbellmanford-hybrid-MR.txt
filename = sys.argv[1]

runs_count = 0
time_sum = 0
with open(filename) as fh:
    for line in fh:
        line = line.rstrip()

        if (line.startswith("window_size")):
            print(line)
        if (line.startswith("num_workers")):
            print(line)
        if (line.startswith("creation_time-tgraph")):
            start_idx = line.rfind(':') + 1
            runtime = float(line[start_idx:].strip())
            print('idx_build=' + str(runtime))
        if (line.startswith("min_degree_cutoff")):
            print(line)
        if (line.startswith("abs_")):
            print(line)
        if (line.startswith("card_")):
            print(line)
        if (line.startswith("n_")):
            print(line)
        if (line.startswith("hist_")):
            print(line)

        # Tally each run.
        if (line.startswith("runtime")):
            start_idx = line.rfind(':') + 1
            runtime = float(line[start_idx:].strip())
            time_sum += runtime
            runs_count += 1

        # Last run prints total avg runtime and resets counters.
        if (line.startswith("--")):
            avg = float(time_sum / runs_count)
            print('avg_runtime=%f' % avg)
            runs_count = 0
            time_sum = 0
