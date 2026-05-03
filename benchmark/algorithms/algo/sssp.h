#pragma once

#include <climits>

#include "../bench_common.h"
#include "algorithms/static/static_common.h"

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


// Unit-weight Bellman-Ford on the static extracted graph.
SSSPResult StaticSSSP(uintV source, const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  VertexSet frontier(1, source);

  int iter = 0;
  while (!frontier.empty() && iter < (int)n - 1) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          int du = dist[u];
          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            int new_dist = du + 1;  // unit weight
            if (write_min(&dist[v], new_dist)) return v;
            return kNoVertex;
          });
        }));

    auto next = parlay::filter(next_candidates,
                               [](uintV v) { return v != kNoVertex; });
    frontier = parlay::remove_duplicates(next);
    iter++;
  }

  auto reachable_flags = parlay::tabulate<size_t>(n, [&](size_t i) {
    return dist[i] < INF ? 1 : 0;
  });
  size_t reachable = parlay::reduce(reachable_flags, parlay::addm<size_t>());

  return {std::move(dist), reachable, iter};
}