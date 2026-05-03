#pragma once

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "bfs_core.h"

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS(uintV source, const GraphT& G,
                   const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto edge_sets = G.vertex_map(frontier, [&](uintV u) {
      return G.get_edges(u, preds);
    });
    auto all_edges = parlay::flatten(edge_sets);

    auto candidates = G.edge_map(all_edges, [&](const EdgeT& e) -> uintV {
      bool expected = false;
      if (!visited[e.v].load(std::memory_order_relaxed) &&
          visited[e.v].compare_exchange_strong(expected, true,
                                               std::memory_order_relaxed)) {
        return e.v;
      }
      return kNoVertex;
    });

    frontier = parlay::filter(candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS_StreamingHybrid(uintV source, const GraphT& G,
                                   const std::vector<PredT>& preds,
                                   int64_t degree_threshold_flag) {
  const uintV n = G.num_vertices();
  if (source >= n) return 0;

  const bool always_use_foreach = (degree_threshold_flag < 0);
  const size_t thr = always_use_foreach ? 0 : (size_t)degree_threshold_flag;

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    if (!always_use_foreach && all.size() <= thr) {
      for (const auto& e : all) {
        if (MatchAllPredicates(preds, e)) emit(e.v);
      }
    } else {
      G.for_each_edge(u, preds, [&](const EdgeT& e) { emit(e.v); });
    }
  };

  return BFSCore(source, n, enum_neighbors);
}


size_t StaticBFS(uintV source, const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            bool expected = false;
            if (!visited[v].load(std::memory_order_relaxed) &&
                visited[v].compare_exchange_strong(expected, true,
                                                   std::memory_order_relaxed)) {
              return v;
            }
            return kNoVertex;
          });
        }));

    frontier = parlay::filter(next_candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

// Static BFS on CSR snapshot (outgoing adjacency).
template <class CSR>
size_t StaticBFS_Streaming(uintV source, const CSR& csr) {

  auto enum_neighbors = [&](uintV u, auto&& visit) {
    size_t l = (size_t)csr.offsets[u];
    size_t r = (size_t)csr.offsets[u + 1];
    for (size_t i = l; i < r; i++) visit(csr.edges[i]);
  };

  return BFSCore(source, csr.n, enum_neighbors);
}



static size_t StaticBFS_Serial(uintV source, const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (source >= n) return 0;

  std::vector<uint8_t> visited(n, 0);
  visited[source] = 1;

  std::vector<uintV> frontier;
  std::vector<uintV> next;
  frontier.reserve(1024);
  next.reserve(1024);

  frontier.push_back(source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    next.clear();

    for (uintV u : frontier) {
      const size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);

      for (size_t i = 0; i < deg; ++i) {
        const uintV v = nbrs[i];
        if (!visited[v]) {
          visited[v] = 1;
          next.push_back(v);
          ++visited_cnt;
        }
      }
    }

    frontier.swap(next);
  }

  return visited_cnt;
}
