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
