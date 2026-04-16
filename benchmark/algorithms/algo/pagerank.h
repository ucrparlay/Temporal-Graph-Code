#pragma once

#include <cmath>

#include "algorithms/bench_common.h"

struct PageRankResult {
  parlay::sequence<double> ranks;
  int iterations;
};

template <class GraphT, class EdgeT, class PredT>
PageRankResult TemporalPageRank(const GraphT& G,
                                const std::vector<PredT>& preds,
                                int max_iters, double damping,
                                double epsilon) {
  uintV n = G.num_vertices();
  double one_over_n = 1.0 / n;
  double added_constant = (1.0 - damping) * one_over_n;

  VertexSet all = AllVertices(n);

  auto degree = G.vertex_map(all, [&](uintV u) -> size_t {
    return G.num_neighbors(u, preds);
  });

  auto p_curr = parlay::tabulate<double>(n, [&](size_t) { return one_over_n; });
  auto p_next = parlay::sequence<double>(n, 0.0);

  int iter = 0;
  for (; iter < max_iters; iter++) {
    G.vertex_map(all, [&](uintV i) {
      p_next[i] = 0.0;
      return 0;
    });

    G.vertex_map(all, [&](uintV u) {
      if (degree[u] == 0) return 0;
      double contrib = p_curr[u] / (double)degree[u];
      auto edges = G.get_edges(u, preds);
      G.edge_map(edges, [&](const EdgeT& e) {
        write_add(&p_next[e.v], contrib);
        return 0;
      });
      return 0;
    });

    G.vertex_map(all, [&](uintV i) {
      p_next[i] = damping * p_next[i] + added_constant;
      return 0;
    });

    auto diffs = G.vertex_map(all, [&](uintV i) -> double {
      return std::abs(p_next[i] - p_curr[i]);
    });
    double l1_norm = parlay::reduce(diffs, parlay::addm<double>());

    std::swap(p_curr, p_next);

    if (l1_norm < epsilon) {
      iter++;
      break;
    }
  }

  return {std::move(p_curr), iter};
}
