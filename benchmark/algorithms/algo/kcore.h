#pragma once

#include "algorithms/bench_common.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

template <class GraphT, class EdgeT, class PredT>
KCoreResult TemporalKCore(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)adj[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  VertexSet active_set = AllVertices(n);

  uintV largest_core = 0;

  while (!active_set.empty()) {
    int min_deg = parlay::reduce(
        parlay::map(active_set, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<int>());
    uintV k = (uintV)min_deg + 1;

    while (true) {
      auto to_remove = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      G.vertex_map(to_remove, [&](uintV v) {
        core_numbers[v] = k - 1;
        degrees[v] = -1;
        return 0;
      });

      auto edge_sets = G.vertex_map(to_remove, [&](uintV u) -> const EdgeSet<EdgeT>& {
        return adj[u];
      });
      auto all_edges = parlay::flatten(edge_sets);

      G.edge_map(all_edges, [&](const EdgeT& e) {
        if (degrees[e.v] >= 0) {
          __sync_fetch_and_add(&degrees[e.v], -1);
        }
        return 0;
      });

      active_set = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] >= 0;
      });
    }

    largest_core = k - 1;
  }

  return {std::move(core_numbers), largest_core};
}
