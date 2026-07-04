#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <utility>
#include <vector>

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "algorithms/algo/scc_pasgal.h"
struct SCCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

namespace scc_detail {
  inline std::pair<size_t, size_t> CountComponents(
      const parlay::sequence<uintV>& ids) {
    if (ids.empty()) return {0, 0};

    auto comp_count = parlay::histogram_by_key(
        parlay::tabulate<uintV>(ids.size(), [&](size_t i) {
          return ids[i];
        }));

    size_t largest = 0;
    for (auto& [id, cnt] : comp_count) {
      largest = std::max(largest, (size_t)cnt);
    }

    return {comp_count.size(), largest};
  }
}


// Keep Tarjan for correctness comparison only.
template <class GraphT, class EdgeT, class PredT>
SCCResult TemporalSCC_Tarjan(const GraphT& G, const std::vector<PredT>& preds) {
  const uintV n = G.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  VertexSet all = AllVertices(n);

  parlay::sequence<parlay::sequence<uintV>> adj(n);

  G.vertex_map(all, [&](uintV u) {
    auto edges = G.get_edges(u, preds);

    std::vector<uintV> local;
    std::mutex local_lock;

    G.edge_map(edges, [&](const EdgeT& e) {
      uintV v = e.v;
      if (v < n) {
        std::lock_guard<std::mutex> guard(local_lock);
        local.push_back(v);
      }
      return 0;
    });

    adj[u] = parlay::sequence<uintV>(local.begin(), local.end());
    return 0;
  });

  const int64_t UNVISITED = -1;

  std::vector<int64_t> index(n, UNVISITED);
  std::vector<int64_t> lowlink(n, 0);
  std::vector<uintV> stack;
  std::vector<char> on_stack(n, 0);

  auto comp = parlay::tabulate<uintV>(n, [](size_t) {
    return std::numeric_limits<uintV>::max();
  });

  int64_t next_index = 0;
  uintV next_comp_id = 0;

  auto dfs = [&](auto&& self, uintV u) -> void {
    index[u] = next_index;
    lowlink[u] = next_index;
    next_index++;

    stack.push_back(u);
    on_stack[u] = 1;

    for (uintV v : adj[u]) {
      if (index[v] == UNVISITED) {
        self(self, v);
        lowlink[u] = std::min(lowlink[u], lowlink[v]);
      } else if (on_stack[v]) {
        lowlink[u] = std::min(lowlink[u], index[v]);
      }
    }

    if (lowlink[u] == index[u]) {
      while (true) {
        uintV v = stack.back();
        stack.pop_back();
        on_stack[v] = 0;

        comp[v] = next_comp_id;

        if (v == u) break;
      }
      next_comp_id++;
    }
  };

  for (uintV u = 0; u < n; ++u) {
    if (index[u] == UNVISITED) {
      dfs(dfs, u);
    }
  }

  auto [num_components, largest] = scc_detail::CountComponents(comp);

  return SCCResult{std::move(comp), num_components, largest, 1};
}
template <class GraphT, class EdgeT, class PredT>
SCCResult TemporalSCC_PASGAL(const GraphT& G, const std::vector<PredT>& preds) {
  const uintV n = G.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  auto H = scc_detail::BuildDirectedCSR<GraphT, EdgeT, PredT>(G, preds);

  auto labels = scc_pasgal::RunPasgalSCC(H);

  auto comp = parlay::tabulate<uintV>(n, [&](size_t i) {
    return static_cast<uintV>(labels[i] & scc_pasgal::SCC::VAL_MASK);
  });

  auto [num_components, largest] = scc_detail::CountComponents(comp);

  return SCCResult{std::move(comp), num_components, largest, 1};
}
template <class GraphT, class EdgeT, class PredT>
SCCResult TemporalSCC(const GraphT& G, const std::vector<PredT>& preds) {
  //return TemporalSCC_Tarjan<GraphT, EdgeT, PredT>(G, preds);
  return TemporalSCC_PASGAL<GraphT, EdgeT, PredT>(G, preds);
}