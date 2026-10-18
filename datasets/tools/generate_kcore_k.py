#!/usr/bin/env python3
"""Exact maximum core number of a simple undirected temporal edge union.

Expected O(n+m) time / O(n+m) memory with Python hash tables, where m is
number of DISTINCT undirected pairs. Input: whitespace-separated u v t.
"""
import argparse
import os
import random
import tempfile
from array import array


def load_graph(path):
    ids = {}
    neighbors = []
    edge_count = 0
    with open(path, 'r', encoding='utf-8', buffering=4 * 1024 * 1024) as f:
        for line_no, line in enumerate(f, 1):
            if not line.strip() or line.lstrip().startswith('#'):
                continue
            fields = line.split()
            if len(fields) != 3:
                raise ValueError(f'{path}:{line_no}: expected exactly 3 columns: u v t')
            a, b = int(fields[0]), int(fields[1])
            if a == b:
                continue
            if a not in ids:
                ids[a] = len(neighbors)
                neighbors.append(set())
            if b not in ids:
                ids[b] = len(neighbors)
                neighbors.append(set())
            u, v = ids[a], ids[b]
            if v not in neighbors[u]:
                neighbors[u].add(v)
                neighbors[v].add(u)
                edge_count += 1
    return neighbors, edge_count


def max_core_number(neighbors):
    """Batagelj-Zaversnik bucket algorithm: O(n+m) after graph construction."""
    n = len(neighbors)
    if n == 0:
        return 0
    deg = [len(adj) for adj in neighbors]
    max_degree = max(deg)
    bin_start = [0] * (max_degree + 1)
    for d in deg:
        bin_start[d] += 1
    start = 0
    for d, count in enumerate(bin_start):
        bin_start[d] = start
        start += count
    pos = [0] * n
    vert = [0] * n
    next_pos = bin_start.copy()
    for v, d in enumerate(deg):
        p = next_pos[d]
        pos[v] = p
        vert[p] = v
        next_pos[d] += 1
    # bin_start still stores the original start index of each degree bucket.
    # next_pos (not bin_start) was advanced while placing vertices.
    # Do not shift bin_start here: shifting it corrupts the degree buckets.
    k_max = 0
    for i in range(n):
        v = vert[i]
        dv = deg[v]
        if dv > k_max:
            k_max = dv
        for u in neighbors[v]:
            if deg[u] > dv:
                du = deg[u]
                pu = pos[u]
                pw = bin_start[du]
                w = vert[pw]
                if u != w:
                    vert[pu], vert[pw] = w, u
                    pos[u], pos[w] = pw, pu
                bin_start[du] += 1
                deg[u] -= 1
    return k_max


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', help='timestamp.txt with u v t')
    parser.add_argument('-o', '--output', required=True, help='output kcore_k.txt')
    parser.add_argument('-n', '--num-k', type=int, default=10)
    parser.add_argument('--seed', type=int, default=42)
    args = parser.parse_args()
    if args.num_k < 1:
        parser.error('--num-k must be positive')
    graph, edges = load_graph(args.input)
    n = len(graph)
    max_k = max_core_number(graph)
    # k=0 only for edgeless graphs. Otherwise sample distinct positive k
    # when possible, use replacement only if k_max < n requested.
    rng = random.Random(args.seed)
    if max_k == 0:
        ks = [0] * args.num_k
    elif max_k >= args.num_k:
        ks = sorted(rng.sample(range(1, max_k + 1), args.num_k))
    else:
        ks = sorted(list(range(1, max_k + 1)) + [rng.randint(1, max_k) for _ in range(args.num_k - max_k)])
    output_dir = os.path.dirname(os.path.abspath(args.output))
    os.makedirs(output_dir, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix='.kcore_k.', dir=output_dir, text=True)
    try:
        with os.fdopen(fd, 'w') as fout:
            for k in ks:
                fout.write(f'{k}\n')
        os.replace(tmp, args.output)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)
    print(f'[KCore] vertices_with_edges={n} unique_undirected_edges={edges} max_k={max_k}')
    print(f'[KCore] k_values={ks}')
    print(f'[KCore] output={args.output}')


if __name__ == '__main__':
    main()
