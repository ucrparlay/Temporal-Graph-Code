#!/usr/bin/env python3
import csv
from collections import defaultdict

rows = []
with open('benchmark_results.csv', 'r') as f:
    reader = csv.DictReader(f)
    for r in reader:
        rows.append(r)

groups = defaultdict(dict)
for r in rows:
    key = (r['graph'], r['algorithm'], r['window_pct'])
    groups[key][r['mode']] = r

window_order = ['0-25pct', '25-50pct', '50-75pct', '75-100pct', '0-50pct', '50-100pct', '0-100pct']
algos = ['bfs', 'sssp', 'pagerank', 'cc', 'kcore']
algo_names = {'bfs': 'BFS', 'sssp': 'SSSP', 'pagerank': 'PageRank', 'cc': 'Connected Components', 'kcore': 'K-Core'}

seen = set()
graph_order = []
for r in rows:
    if r['graph'] not in seen:
        seen.add(r['graph'])
        graph_order.append(r['graph'])

with open('benchmark_comparison.csv', 'w', newline='') as f:
    writer = csv.writer(f)
    for algo in algos:
        writer.writerow([algo_names[algo]])
        writer.writerow(['Graph', 'Window', 'Temporal Time (s)', 'Baseline Algo (s)',
                         'Baseline Extract (s)', 'Baseline Total (algo+extract)',
                         'Speedup vs Algo Only', 'Speedup vs Total (algo+extract)',
                         'Num Vertices', 'Num Edges', 'Extra Info'])
        for graph in graph_order:
            for window in window_order:
                key = (graph, algo, window)
                if key not in groups:
                    continue
                t = groups[key].get('temporal', {})
                b = groups[key].get('static', {})
                t_time = t.get('avg_time_s', '')
                b_time = b.get('avg_time_s', '')
                b_extract = b.get('extract_s', '')
                num_v = t.get('num_vertices', '') or b.get('num_vertices', '')
                num_e = t.get('num_edges', '') or b.get('num_edges', '')
                extra = t.get('extra_info', '') or b.get('extra_info', '')
                b_total = ''
                if b_time and b_extract and b_time != 'FAILED':
                    try:
                        b_total = str(round(float(b_time) + float(b_extract), 6))
                    except ValueError:
                        pass
                speedup_algo = ''
                speedup_total = ''
                if t_time and b_time and t_time != 'FAILED' and b_time != 'FAILED':
                    try:
                        speedup_algo = str(round(float(b_time) / float(t_time), 2)) + 'x'
                    except (ValueError, ZeroDivisionError):
                        pass
                if t_time and b_total and t_time != 'FAILED':
                    try:
                        speedup_total = str(round(float(b_total) / float(t_time), 2)) + 'x'
                    except (ValueError, ZeroDivisionError):
                        pass
                writer.writerow([graph, window, t_time, b_time, b_extract, b_total,
                                 speedup_algo, speedup_total, num_v, num_e, extra])
        writer.writerow([])

print('Done: benchmark_comparison.csv')
