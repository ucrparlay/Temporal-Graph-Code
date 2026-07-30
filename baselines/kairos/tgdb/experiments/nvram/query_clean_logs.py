#!/bin/bash/python
import sys

filename = sys.argv[1]
N_RUNS = int(sys.argv[2])

query_map = {
    'All Edges': 'Q1',
    'upper left': 'Q2',
    'upper right': 'Q3',
    'small random': 'Q4'
}

runs_count = {}
time_sum = {}
for query in query_map.keys():
    runs_count[query_map[query]] = 0
    time_sum[query_map[query]] = 0

with open(filename) as fh:
    #runtime_nanosecs = 0

    # CILK_NWORKERS
    # num_vertices = 2000
    # num_edges = 2000000
    # Temporal Path (Earliest Arrival): Running time_sum : PBBS-time_sum: 0.135
    for line in fh:
        line = line.rstrip()

        if (line.startswith('CILK')):
            print(line)
        if (line.startswith('num_')):
            print(line)

#        if (line.startswith('true_time')):
#            runtime_nanosecs = int(line.split('=')[1])
#            print('runtime_nanosecs=%s' % runtime_nanosecs)

# Syntax is "PSTQuery query name Running time : PBBS-time"
        if (line.startswith('PSTQuery') and 'PBBS-time' in line):
            query = ' '.join(
                line.split()[1:3])  # 2 words after the first space
            query_number = query_map[query]

            # Runtime comes after the last ':'
            start_idx = line.rfind(':') + 1
            runtime = float(line[start_idx:].strip())
            time_sum[query_number] += runtime  # runtime_nanosecs
            runs_count[query_number] += 1

            # Last run prints total avg runtime and resets counters.
            if (runs_count[query_number] == N_RUNS):
                print('%s,avg_%s_runs=%f' %
                      (query_number, N_RUNS,
                       float(time_sum[query_number] / N_RUNS)))
                runs_count[query_number] = 0
                time_sum[query_number] = 0
