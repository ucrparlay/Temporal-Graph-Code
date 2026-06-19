#pragma once

#include <limits>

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


// Direction-optimizing (Beamer / PASGAL-style) BFS on the symmetrized static
// CSR. Returns the number of vertices reachable from `source` (incl. itself).
//
// Each level runs either top-down (push: scan out-edges of the frontier) or
// bottom-up (pull: every unvisited vertex looks for a neighbour already at the
// current level), picked by the frontier-size heuristic PASGAL uses
// (sparse iff frontier_size * SPARSE_TH < n). The extracted graph is symmetric
// (bidirectional=true), so SG.neighbors() is both the out- and in-adjacency.
//
// `dist[v]` holds the BFS level (UINT32_MAX = unvisited). A vertex is "in the
// current frontier" iff dist[v] == level, which is what the pull step tests —
// no separate frontier bitmap needed. Within a level the algorithm is either
// fully push or fully pull, so the only concurrent writes are the lock-free
// claims (CAS in push; single-owner store in pull), both race-free.
size_t StaticBFS(uintV source, const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (source >= n) return 0;

  constexpr uintV INF = std::numeric_limits<uintV>::max();
  constexpr size_t SPARSE_TH = 20;  // sparse iff frontier_size * 20 < n

  auto dist = parlay::sequence<uintV>(n, INF);
  dist[source] = 0;
  VertexSet frontier(1, source);
  size_t visited_cnt = 1;
  uintV level = 0;

  while (!frontier.empty()) {
    const uintV next_level = level + 1;
    VertexSet next;

    if (frontier.size() * SPARSE_TH < (size_t)n) {
      // ---- top-down (push) ----
      auto cand = parlay::flatten(parlay::map(frontier, [&](uintV u) {
        const size_t deg = SG.degree(u);
        const uintV* nbrs = SG.neighbors(u);
        return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
          uintV v = nbrs[i];
          if (dist[v] == INF &&
              atomic_compare_and_swap(&dist[v], INF, next_level)) {
            return v;
          }
          return kNoVertex;
        });
      }));
      next = parlay::filter(cand, [](uintV v) { return v != kNoVertex; });
    } else {
      // ---- bottom-up (pull) ----
      auto cand = parlay::tabulate<uintV>(n, [&](size_t vv) -> uintV {
        uintV v = (uintV)vv;
        if (dist[v] != INF) return kNoVertex;
        const size_t deg = SG.degree(v);
        const uintV* nbrs = SG.neighbors(v);
        for (size_t i = 0; i < deg; ++i) {
          if (dist[nbrs[i]] == level) {
            dist[v] = next_level;  // single owner (index v) writes this cell
            return v;
          }
        }
        return kNoVertex;
      });
      next = parlay::filter(cand, [](uintV v) { return v != kNoVertex; });
    }

    visited_cnt += next.size();
    frontier = std::move(next);
    level = next_level;
  }

  return visited_cnt;
}

// Original parallel push BFS (kept for A/B verification / fallback).
inline size_t StaticBFS_Simple(uintV source, const StaticGraph& SG) {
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
