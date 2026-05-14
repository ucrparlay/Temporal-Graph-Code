#pragma once

#include "algorithms/bench_common.h"

// --------------- Static graph (plain CSR) ---------------

struct StaticGraph {
  uintV n;
  parlay::sequence<size_t> offsets;  // size n+1
  parlay::sequence<uintV> edges;     // flattened neighbors

  uintV num_vertices() const { return n; }
  size_t num_edges() const { return edges.size(); }

  size_t degree(uintV u) const { return offsets[u + 1] - offsets[u]; }
  const uintV* neighbors(uintV u) const { return edges.data() + offsets[u]; }
};

// --------------- Build static CSR from temporal graph + predicates ---------------

struct ExtractionResult {
  StaticGraph sg;
  double extract_time_s;
};

template <class GraphT, class PredT>
inline ExtractionResult ExtractStaticGraph(const GraphT& G,
                                           const std::vector<PredT>& preds) {
  auto t0 = Clock::now();

  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  // Get filtered edge lists per vertex
  auto per_vertex = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });

  // Compute offsets
  parlay::sequence<size_t> offsets(n + 1);
  offsets[0] = 0;
  for (uintV u = 0; u < n; u++) {
    offsets[u + 1] = offsets[u] + per_vertex[u].size();
  }

  // Flatten into edges array
  parlay::sequence<uintV> edges =
      parlay::sequence<uintV>::uninitialized(offsets[n]);
  parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
    uintV u = (uintV)uu;
    size_t off = offsets[u];
    for (size_t i = 0; i < per_vertex[u].size(); i++) {
      edges[off + i] = per_vertex[u][i].v;
    }
  });

  auto t1 = Clock::now();
  double elapsed = SecondsSince(t0, t1);
  std::cout << "[extract] n=" << n << " m=" << offsets[n]
            << " extract_s=" << elapsed << "\n";

  ExtractionResult result{
      StaticGraph{n, std::move(offsets), std::move(edges)}, elapsed};
  return result;
}

// --------------- Per-window edge multiplicity stats ---------------
//
// For a given time window, "duplicate" edges are pairs (u, v) that occur
// more than once among the edges matching the time predicate. Since
// StaticGraph already stores neighbors grouped by source in CSR, we just
// count distinct v's inside each u's neighbor slice and sum.
//
// total_edges          : SG.num_edges() — edges in this window
// unique_directed_edges: distinct (u, v) directed pairs in this window
// duplicate_edges      : total_edges - unique_directed_edges
//
// Values are post-bidirectional-doubling (matches the rest of the
// benchmark output).
inline EdgeDupStats ComputeStaticGraphDupStats(const StaticGraph& SG) {
  auto t0 = Clock::now();
  size_t total = SG.num_edges();
  if (total == 0) {
    auto t1 = Clock::now();
    return {0, 0, 0, SecondsSince(t0, t1)};
  }
  // Build (u << 32) | v keys for every edge, sort globally, count
  // adjacent-equals. Since edges in the CSR are already grouped by u,
  // the resulting sort is cheap (every u's slice is already contiguous).
  parlay::sequence<uint64_t> keys =
      parlay::sequence<uint64_t>::uninitialized(total);
  parlay::parallel_for(0, (size_t)SG.n, [&](size_t uu) {
    uintV u = (uintV)uu;
    size_t l = SG.offsets[u];
    size_t r = SG.offsets[u + 1];
    uint64_t up = ((uint64_t)u) << 32;
    for (size_t i = l; i < r; ++i) {
      keys[i] = up | (uint64_t)SG.edges[i];
    }
  });
  parlay::integer_sort_inplace(keys, [](uint64_t k) { return k; });
  auto is_first = parlay::tabulate(total, [&](size_t i) -> size_t {
    return (i == 0 || keys[i] != keys[i - 1]) ? 1 : 0;
  });
  size_t unique_dir = parlay::reduce(is_first);
  auto t1 = Clock::now();
  return {total, unique_dir, total - unique_dir, SecondsSince(t0, t1)};
}

// Emit the `[query_info]` line consumed by run_benchmarks.sh. Carries
// per-window edge count plus duplicate / unique-directed counts. Static
// benchmarks call this once after building the static CSR; csv_pivot.py
// reuses these values for the matching temporal row of the same window.
inline void EmitQueryInfo(const StaticGraph& SG) {
  auto s = ComputeStaticGraphDupStats(SG);
  std::cout << "[query_info] window_edges=" << s.total_edges
            << " window_unique_directed=" << s.unique_directed_edges
            << " window_duplicate=" << s.duplicate_edges
            << " dup_stats_s=" << s.stats_s << "\n";
}
