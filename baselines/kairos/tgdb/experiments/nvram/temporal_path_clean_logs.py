#!/bin/bash/python
import sys

filename = sys.argv[1]
N_RUNS = int(sys.argv[2])

runs_count = 0
time_sum = 0
with open(filename) as fh:
    # CILK_NWORKERS
    # num_vertices = 2000
    # num_edges = 2000000
    # TemporalPath (Earliest Arrival): Running time_sum : PBBS-time_sum: 0.135
    for line in fh:
        line = line.rstrip()

        if (line.startswith("CILK")):
            print(line)
        if (line.startswith("num_")):
            print(line)
        if (line.startswith("TemporalPath (")):
            start_idx = line.rfind(':') + 1
            runtime = float(line[start_idx:].strip())
            time_sum += runtime
            runs_count += 1

        # Last run prints total avg runtime and resets counters.
        if (runs_count == N_RUNS):
            print('avg_%s_runs=%f' % (N_RUNS, float(time_sum / N_RUNS)))
            runs_count = 0
            time_sum = 0
