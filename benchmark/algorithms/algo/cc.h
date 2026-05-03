#pragma once

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"

struct CCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

template <class GraphT, class EdgeT, class PredT>
CCResult TemporalCC(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    G.vertex_map(all, [&](uintV u) {
      auto edges = G.get_edges(u, preds);
      G.edge_map(edges, [&](const EdgeT& e) {
        if (write_min(&ids[e.v], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
        return 0;
      });
      return 0;
    });

    changed = any_changed.load(std::memory_order_relaxed);
    iter++;
  }

  auto comp_count = parlay::histogram_by_key(
      parlay::tabulate<uintV>(n, [&](size_t i) { return ids[i]; }));
  size_t num_components = comp_count.size();
  size_t largest = 0;
  for (auto& [id, cnt] : comp_count) {
    if (cnt > largest) largest = cnt;
  }

  return {std::move(ids), num_components, largest, iter};
}

CCResult StaticCC(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);
      for (size_t i = 0; i < deg; i++) {
        if (write_min(&ids[nbrs[i]], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
      }
    });

    changed = any_changed.load(std::memory_order_relaxed);
    iter++;
  }

  auto comp_count = parlay::histogram_by_key(
      parlay::tabulate<uintV>(n, [&](size_t i) { return ids[i]; }));
  size_t num_components = comp_count.size();
  size_t largest = 0;
  for (auto& [id, cnt] : comp_count) {
    if (cnt > largest) largest = cnt;
  }

  return {std::move(ids), num_components, largest, iter};
}