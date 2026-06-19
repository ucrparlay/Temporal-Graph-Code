#!/usr/bin/env python3
"""Independent oracle for the historical k-core baseline.

Reads the SAME txt input as baseline.cpp ("u v t" per line, '#' comments),
projects the graph onto [ts_start, ts_end] as a simple undirected graph
(multi-edges merged, self-loops dropped), and computes the k-core by plain
peeling. Prints a line in the same shape as the baseline so you can diff:

    kcore_size=<N>
    <sorted vertex ids, one per line>   (only with --print_core)

If the `networkx` package is available it ALSO computes the k-core with
nx.k_core and asserts the two agree -- a fully independent third-party check.

Usage:
    python3 verify.py --input tiny.txt --ts_start 5 --ts_end 5 --k 3 --print_core
"""
import argparse
import sys


def load(path):
    edges = []
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line or line[0] in "#%":
                continue
            parts = line.split()
            if len(parts) < 3:
                continue
            u, v, t = int(parts[0]), int(parts[1]), int(parts[2])
            edges.append((u, v, t))
    return edges


def project(edges, ts, te):
    """Simple undirected adjacency over the window (multi-edges merged)."""
    adj = {}
    for u, v, t in edges:
        if ts <= t <= te and u != v:
            adj.setdefault(u, set()).add(v)
            adj.setdefault(v, set()).add(u)
    return adj


def k_core(adj, k):
    deg = {u: len(nbrs) for u, nbrs in adj.items()}
    removed = set()
    queue = [u for u, d in deg.items() if d < k]
    while queue:
        u = queue.pop()
        if u in removed:
            continue
        removed.add(u)
        for w in adj[u]:
            if w in removed:
                continue
            deg[w] -= 1
            if deg[w] < k:
                queue.append(w)
    return sorted(u for u in adj if u not in removed)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--input", required=True)
    ap.add_argument("--ts_start", type=int, default=0)
    ap.add_argument("--ts_end", type=int, default=2**32 - 1)
    ap.add_argument("--k", type=int, required=True)
    ap.add_argument("--print_core", action="store_true")
    args = ap.parse_args()

    edges = load(args.input)
    adj = project(edges, args.ts_start, args.ts_end)
    core = k_core(adj, args.k)

    # Optional independent cross-check with networkx.
    try:
        import networkx as nx
        G = nx.Graph()
        for u, nbrs in adj.items():
            G.add_node(u)
            for v in nbrs:
                G.add_edge(u, v)
        nx_core = sorted(nx.k_core(G, args.k).nodes()) if args.k >= 1 else core
        if nx_core != core:
            print(f"MISMATCH vs networkx: ours={core} nx={nx_core}",
                  file=sys.stderr)
            sys.exit(2)
        print("# networkx agrees", file=sys.stderr)
    except ImportError:
        pass

    print(f"kcore_size={len(core)}")
    if args.print_core:
        for v in core:
            print(v)


if __name__ == "__main__":
    main()
