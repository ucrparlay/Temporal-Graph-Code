"""
Baseline online historical k-core query.

Reference:
    Michael Yu, Dong Wen, Lu Qin, Ying Zhang, Wenjie Zhang, Xuemin Lin.
    "On Querying Historical K-Cores."
    PVLDB 14(11): 2033-2045, 2021.

Problem:
    Given a temporal graph G = (V, E) where each temporal edge is a triple
    (u, v, t), a query time window [ts, te] and an integer k, return the
    k-core of the projected graph G[ts, te].

Projected graph G[ts, te]:
    Take every temporal edge (u, v, t) with ts <= t <= te and treat it
    as an undirected edge (u, v). Multi-edges between the same pair
    of endpoints at different timestamps are merged into a single
    unlabeled undirected edge. Vertices not incident to any kept
    edge are not in V(G[ts, te]).

k-core:
    The maximal subgraph in which every vertex has degree >= k.

This file is the plain online baseline: build the projection, then run
standard peeling. No index, no time-window pruning, no precomputation.
"""

from collections import defaultdict


def load_temporal_graph(path):
    """Read a temporal edge list. Each non-empty, non-comment line is 'u v t'."""
    edges = []
    with open(path, "r") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#") or line.startswith("%"):
                continue
            parts = line.split()
            u, v, t = int(parts[0]), int(parts[1]), int(parts[2])
            if u == v:
                continue
            edges.append((u, v, t))
    return edges


def project(edges, ts, te):
    """Build G[ts, te] as an adjacency-set dict, merging multi-edges."""
    adj = defaultdict(set)
    for u, v, t in edges:
        if ts <= t <= te:
            adj[u].add(v)
            adj[v].add(u)
    return adj


def k_core(adj, k):
    """
    Peel the input graph to its k-core and return the surviving vertex set.

    Standard peeling: repeatedly remove any vertex whose current degree in
    the remaining graph is below k, until no such vertex exists.
    """
    deg = {v: len(nbrs) for v, nbrs in adj.items()}
    removed = set()
    queue = [v for v, d in deg.items() if d < k]
    while queue:
        v = queue.pop()
        if v in removed:
            continue
        removed.add(v)
        for w in adj[v]:
            if w in removed:
                continue
            deg[w] -= 1
            if deg[w] < k:
                queue.append(w)
    return {v for v in adj if v not in removed}


def historical_k_core(edges, k, ts, te):
    """Online baseline for the historical k-core query."""
    adj = project(edges, ts, te)
    return k_core(adj, k)


def main():
    import argparse
    parser = argparse.ArgumentParser(
        description="Baseline online historical k-core query "
                    "(Yu et al., PVLDB 2021)."
    )
    parser.add_argument("graph", help="path to a 'u v t' temporal edge list")
    parser.add_argument("--k", type=int, required=True)
    parser.add_argument("--ts", type=int, required=True)
    parser.add_argument("--te", type=int, required=True)
    args = parser.parse_args()

    edges = load_temporal_graph(args.graph)
    core = historical_k_core(edges, args.k, args.ts, args.te)
    print(f"|V(k-core)| = {len(core)} for k={args.k}, window=[{args.ts},{args.te}]")
    for v in sorted(core):
        print(v)


if __name__ == "__main__":
    main()
