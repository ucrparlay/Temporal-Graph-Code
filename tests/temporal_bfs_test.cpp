#include "../benchmark/algorithms/algo/bfs_core.h"

#include <gtest/gtest.h>

#include <vector>

#include "interval_tree.h"
#include "temporal_graph.h"

namespace {

using Weight = uint32_t;
using Graph = TemporalGraph<Weight, TimeInterval, IntervalTreeContainer<Weight>>;
using Edge = typename Graph::Edge;
using Predicate = typename Graph::Predicate;

// -----------------------------------------------------------------------------
// Helper predicates
// -----------------------------------------------------------------------------
struct PredTrue {
  bool operator()(const Edge&) const { return true; }
};

struct PredToV1Only {
  bool operator()(const Edge& e) const { return e.v == 1; }
};

struct PredNotToV2 {
  bool operator()(const Edge& e) const { return e.v != 2; }
};

// -----------------------------------------------------------------------------
// Helper: make interval edge
// -----------------------------------------------------------------------------
Edge MakeEdge(uintV u, uintV v, Weight w, uintT st, uintT ed) {
  return Edge{u, v, w, {st, ed}};
}

// -----------------------------------------------------------------------------
// Exact copies of benchmark logic, but placed in test TU
// -----------------------------------------------------------------------------
template <typename PredFn>
size_t OnlineBFS_Tree_ForTest(uintV source, const Graph& G, uintT t,
                              PredFn pred_fun) {
  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom(
      [pred_fun](const Edge& e) { return pred_fun(e); }));

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    G.for_each_edge(u, preds, [&](const Edge& e) { emit(e.v); });
  };

  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

template <typename PredFn>
size_t OnlineBFS_Brute_ForTest(uintV source, const Graph& G, uintT t,
                               PredFn pred_fun) {
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    for (const auto& e : all) {
      const auto& ti = e.temporal_info;
      if (ti.first <= t && t <= ti.second && pred_fun(e)) {
        emit(e.v);
      }
    }
  };

  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

template <typename PredFn>
size_t OnlineBFS_Hybrid_ForTest(uintV source, const Graph& G, uintT t,
                                PredFn pred_fun, size_t degree_threshold) {
  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom(
      [pred_fun](const Edge& e) { return pred_fun(e); }));

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    if (all.size() <= degree_threshold) {
      for (const auto& e : all) {
        const auto& ti = e.temporal_info;
        if (ti.first <= t && t <= ti.second && pred_fun(e)) {
          emit(e.v);
        }
      }
    } else {
      G.for_each_edge(u, preds, [&](const Edge& e) { emit(e.v); });
    }
  };

  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

template <typename PredFn>
size_t OnlineBFS_Hybrid_Flattened_ForTest(uintV source, const Graph& G, uintT t,
                                          PredFn pred_fun,
                                          size_t degree_threshold) {
  std::vector<Predicate> preds;
  preds.reserve(2);
  preds.push_back(Predicate::Cover(t));
  preds.push_back(Predicate::Custom(
      [pred_fun](const Edge& e) { return pred_fun(e); }));

  auto count_neighbors = [&](uintV u) -> size_t {
    const auto& all = G.get_edges_ref(u);
    if (all.size() <= degree_threshold) {
      size_t c = 0;
      for (const auto& e : all) {
        const auto& ti = e.temporal_info;
        if (ti.first <= t && t <= ti.second && pred_fun(e)) c++;
      }
      return c;
    } else {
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
      G.for_each_edge(u, preds, [&](const Edge& e) { *w++ = e.v; });
    }
  };

  return BFSCore_Flattened(source, G.num_vertices(), count_neighbors,
                           fill_neighbors);
}

}  // namespace


TEST(OnlineBFSTest, HybridBasicReachability) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(1, 2, 1, 1, 10));

  Graph G(3, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, /*t=*/5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 3);
}


TEST(OnlineBFSTest, HybridTimeFilterBlocksTraversal) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 3));
  edges.push_back(MakeEdge(1, 2, 1, 1, 3));

  Graph G(3, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, /*t=*/5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 1);
}


TEST(OnlineBFSTest, HybridPartialTimeFilter) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(1, 2, 1, 20, 30));

  Graph G(3, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, /*t=*/5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 2);
}


TEST(OnlineBFSTest, HybridPredicateFilterBlocksSpecificEdge) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(1, 2, 1, 1, 10));

  Graph G(3, edges);

  size_t res =
      OnlineBFS_Hybrid_ForTest(0, G, /*t=*/5, PredToV1Only{}, /*thr=*/1);
  EXPECT_EQ(res, 2);
}


TEST(OnlineBFSTest, HybridSourceOnlyWhenNoOutgoingEdge) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(1, 2, 0, 1, 10));
  edges.push_back(MakeEdge(2, 3, 1, 1, 10));

  Graph G(4, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, /*t=*/5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 1);
}


TEST(OnlineBFSTest, BruteTreeHybridAgree) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(0, 2, 1, 1, 10));
  edges.push_back(MakeEdge(1, 3, 2, 1, 10));
  edges.push_back(MakeEdge(2, 4, 3, 1, 10));
  edges.push_back(MakeEdge(4, 5, 4, 1, 10));

  Graph G(6, edges);

  size_t brute = OnlineBFS_Brute_ForTest(0, G, 5, PredTrue{});
  size_t tree = OnlineBFS_Tree_ForTest(0, G, 5, PredTrue{});
  size_t hybrid_small = OnlineBFS_Hybrid_ForTest(0, G, 5, PredTrue{}, 0);
  size_t hybrid_large = OnlineBFS_Hybrid_ForTest(0, G, 5, PredTrue{}, 100);

  EXPECT_EQ(brute, 6);
  EXPECT_EQ(tree, 6);
  EXPECT_EQ(hybrid_small, 6);
  EXPECT_EQ(hybrid_large, 6);

  EXPECT_EQ(brute, tree);
  EXPECT_EQ(brute, hybrid_small);
  EXPECT_EQ(brute, hybrid_large);
}


TEST(OnlineBFSTest, HybridMixedBranchExecution) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));  // deg(0)=1
  edges.push_back(MakeEdge(1, 2, 1, 1, 10));
  edges.push_back(MakeEdge(1, 3, 2, 1, 10));
  edges.push_back(MakeEdge(1, 4, 3, 1, 10));  // deg(1)=3
  edges.push_back(MakeEdge(4, 5, 4, 1, 10));  // deg(4)=1

  Graph G(6, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, 5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 6);
}

TEST(OnlineBFSTest, HybridCombinedTimeAndPredicateFiltering) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));   // 
  edges.push_back(MakeEdge(0, 2, 1, 1, 10));   // predicate 
  edges.push_back(MakeEdge(1, 3, 2, 20, 30));  // 
  edges.push_back(MakeEdge(1, 4, 3, 1, 10));   // 
  edges.push_back(MakeEdge(4, 5, 4, 1, 10));   // 

  Graph G(6, edges);

  size_t res =
      OnlineBFS_Hybrid_ForTest(0, G, 5, PredNotToV2{}, /*thr=*/1);
  EXPECT_EQ(res, 4);  // {0,1,4,5}
}


TEST(OnlineBFSTest, HybridDoesNotDoubleCountRepeatedReachability) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(0, 2, 1, 1, 10));
  edges.push_back(MakeEdge(1, 3, 2, 1, 10));
  edges.push_back(MakeEdge(2, 3, 3, 1, 10));

  Graph G(4, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, 5, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 4);
}


TEST(OnlineBFSTest, HybridTimeIntervalIsClosed) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 5, 10));
  edges.push_back(MakeEdge(1, 2, 1, 10, 20));

  Graph G(3, edges);

  size_t res = OnlineBFS_Hybrid_ForTest(0, G, /*t=*/10, PredTrue{}, /*thr=*/1);
  EXPECT_EQ(res, 3);
}


TEST(OnlineBFSTest, HybridFlattenedAgreesWithNormalHybrid) {
  parlay::sequence<Edge> edges;
  edges.push_back(MakeEdge(0, 1, 0, 1, 10));
  edges.push_back(MakeEdge(0, 2, 1, 1, 10));
  edges.push_back(MakeEdge(1, 3, 2, 1, 10));
  edges.push_back(MakeEdge(2, 4, 3, 1, 10));
  edges.push_back(MakeEdge(4, 5, 4, 1, 10));

  Graph G(6, edges);

  size_t normal =
      OnlineBFS_Hybrid_ForTest(0, G, 5, PredTrue{}, /*thr=*/1);
  size_t flattened =
      OnlineBFS_Hybrid_Flattened_ForTest(0, G, 5, PredTrue{}, /*thr=*/1);

  EXPECT_EQ(normal, 6);
  EXPECT_EQ(flattened, 6);
  EXPECT_EQ(normal, flattened);
}