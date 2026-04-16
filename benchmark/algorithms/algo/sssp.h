#pragma once

#include <climits>

#include "algorithms/bench_common.h"

struct SSSPResult {
  parlay::sequence<int> dist;
  size_t reachable;
  int iterations;
};

template <class GraphT, class EdgeT, class PredT>
SSSPResult TemporalSSSP(uintV source, const GraphT& G,
                        const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  VertexSet frontier(1, source);

  int iter = 0;
  while (!frontier.empty() && iter < (int)n - 1) {
    auto edge_sets = G.vertex_map(frontier, [&](uintV u) {
      return G.get_edges(u, preds);
    });
    auto all_edges = parlay::flatten(edge_sets);

    auto candidates = G.edge_map(all_edges, [&](const EdgeT& e) -> uintV {
      int new_dist = dist[e.u] + e.w;
      if (write_min(&dist[e.v], new_dist)) {
        return e.v;
      }
      return kNoVertex;
    });

    auto next = parlay::filter(candidates,
                               [](uintV v) { return v != kNoVertex; });
    frontier = parlay::remove_duplicates(next);
    iter++;
  }

  VertexSet all = AllVertices(n);
  auto reachable_flags = G.vertex_map(all, [&](uintV i) -> size_t {
    return dist[i] < INF ? 1 : 0;
  });
  size_t reachable = parlay::reduce(reachable_flags, parlay::addm<size_t>());

  return {std::move(dist), reachable, iter};
}
