#pragma once

#include <cmath>

#include "../bench_common.h"
#include "algorithms/static/static_common.h"

DEFINE_uint32(max_iters, 20, "maximum PageRank iterations");
DEFINE_double(damping, 0.85, "PageRank damping factor");
DEFINE_double(epsilon, 1e-6, "convergence threshold (L1 norm)");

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

PageRankResult StaticPageRank(const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  double damping = FLAGS_damping;
  double one_over_n = 1.0 / n;
  double added_constant = (1.0 - damping) * one_over_n;

  auto p_curr = parlay::tabulate<double>(n, [&](size_t) { return one_over_n; });
  auto p_next = parlay::sequence<double>(n, 0.0);

  int iter = 0;
  for (; iter < (int)FLAGS_max_iters; iter++) {
    parlay::parallel_for(0, (size_t)n, [&](size_t i) { p_next[i] = 0.0; });

    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t deg = SG.degree(u);
      if (deg == 0) return;
      double contrib = p_curr[u] / (double)deg;
      const uintV* nbrs = SG.neighbors(u);
      for (size_t i = 0; i < deg; i++) {
        write_add(&p_next[nbrs[i]], contrib);
      }
    });

    parlay::parallel_for(0, (size_t)n, [&](size_t i) {
      p_next[i] = damping * p_next[i] + added_constant;
    });

    auto diffs = parlay::tabulate<double>(n, [&](size_t i) {
      return std::abs(p_next[i] - p_curr[i]);
    });
    double l1_norm = parlay::reduce(diffs, parlay::addm<double>());

    std::swap(p_curr, p_next);
    if (l1_norm < FLAGS_epsilon) {
      iter++;
      break;
    }
  }

  return {std::move(p_curr), iter};
}