#pragma once
#include "bfs_core.h"
#include "temporal_graph.h"
#include "interval_tree.h" 
// Online BFS via brute-force scanning of adjacency lists.
template <typename Graph, typename PredFn>
size_t OnlineBFS_Brute(uintV source, const Graph& G, uintT t, PredFn pred_fun) {
  
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    for (const auto& e : all) {
      const auto& ti = e.temporal_info;
      if (ti.first <= t && t <= ti.second && pred_fun(e)) emit(e.v);
    }
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}
// Online BFS via TemporalGraph neighbor queries.
// FAST: for_each_edge (no allocations).
template <typename Graph, typename PredFn>
size_t OnlineBFS_Tree(uintV source, const Graph& G, uintT t, PredFn pred_fun) {
  using Edge = typename Graph::Edge;
  using Predicate = typename Graph::Predicate;

  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom([&](const Edge& e) { return pred_fun(e); }));

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    G.for_each_edge(u, preds, [&](const Edge& e) { emit(e.v); });
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

// Online BFS via hybrid: brute if outdeg<=thr else tree stabbing.
template <typename Graph, typename PredFn>
size_t OnlineBFS_Hybrid(uintV source, const Graph& G, uintT t, PredFn pred_fun,
                        size_t degree_threshold) {
  using Edge = typename Graph::Edge;
  using Predicate = typename Graph::Predicate;

  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom([&](const Edge& e) { return pred_fun(e); }));

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    if (all.size() <= degree_threshold) {
      for (const auto& e : all) {
        const auto& ti = e.temporal_info;
        if (ti.first <= t && t <= ti.second && pred_fun(e)) emit(e.v);
      }
    } else {
      G.for_each_edge(u, preds, [&](const Edge& e) { emit(e.v); });
    }
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

// Online BFS via hybrid (NEW BFS style):
// For each frontier vertex u, build a *materialized* neighbor list (sequence<uintV>),
// then flatten all neighbors and filter by CAS on visited.
template <typename Graph, typename PredFn>
size_t OnlineBFS_Hybrid_Flattened(uintV source, const Graph& G, uintT t,
                               PredFn pred_fun, size_t degree_threshold) {
  using Edge = typename Graph::Edge;
  using Predicate = typename Graph::Predicate;

  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom([&](const Edge& e) { return pred_fun(e); }));

  auto count_neighbors = [&](uintV u) -> size_t {
    const auto& all = G.get_edges_ref(u);
    if (all.size() <= degree_threshold) {
      // brute exact count
      size_t c = 0;
      for (const auto& e : all) {
        const auto& ti = e.temporal_info;
        if (ti.first <= t && t <= ti.second && pred_fun(e)) c++;
      }
      return c;
    } else {
      // tree exact count
      return (size_t)G.num_neighbors(u, preds);
    }
  };

  auto fill_neighbors = [&](uintV u, uintV* out) {
    const auto& all = G.get_edges_ref(u);
    uintV* w = out;

    if (all.size() <= degree_threshold) {
      for (const auto& e : all) {
        const auto& ti = e.temporal_info;
        if (ti.first <= t && t <= ti.second && pred_fun(e)) {
          *w++ = e.v;
        }
      }
    } else {
      // must emit exactly num_neighbors(u,preds) edges
      G.for_each_edge(u, preds, [&](const Edge& e) { *w++ = e.v; });
    }
  };

  return BFSCore_Flattened(source, G.num_vertices(), count_neighbors, fill_neighbors);
}