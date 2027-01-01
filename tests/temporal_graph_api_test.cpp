#include "temporal_graph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <random>
#include <utility>
#include <vector>

TEST(TemporalGraphApiTest, TimestampPredicatesAndMaps) {
  using W = int;
  using Graph = TemporalTimestampGraph<W>;
  using Edge = typename Graph::Edge;
  using Pred = typename Graph::Predicate;

  parlay::sequence<Edge> edges = {{0, 1, 10, 5},
                                  {0, 2, 20, 15},
                                  {0, 3, 30, 25},
                                  {1, 3, 40, 15}};
  Graph g(4, edges);

  std::vector<Pred> preds{Pred::GreaterThan(10), Pred::LessThanOrEqual(25)};
  auto filtered = g.get_edges(0, preds);
  ASSERT_EQ(filtered.size(), 2);
  EXPECT_EQ(filtered[0].v, 2);
  EXPECT_EQ(filtered[1].v, 3);
  EXPECT_EQ(g.num_neighbors(0, preds), 2);

  VertexSet vs = {0, 1, 2, 3};
  auto degree_counts = g.vertex_map(vs, [&](uintV u) {
    return static_cast<int>(g.get_edges(u).size());
  });
  ASSERT_EQ(degree_counts.size(), 4);
  EXPECT_EQ(degree_counts[0], 3);
  EXPECT_EQ(degree_counts[1], 1);
  EXPECT_EQ(degree_counts[2], 0);
  EXPECT_EQ(degree_counts[3], 0);

  auto mapped_vs = g.edge_map(filtered, [](const Edge& e) { return e.v; });
  ASSERT_EQ(mapped_vs.size(), 2);
  EXPECT_EQ(mapped_vs[0], 2);
  EXPECT_EQ(mapped_vs[1], 3);
}

TEST(TemporalGraphApiTest, IntervalPredicatesAndCustom) {
  using W = int;
  using Graph = TemporalIntervalGraphGeneric<W>;
  using Edge = typename Graph::Edge;
  using Pred = typename Graph::Predicate;

  parlay::sequence<Edge> edges = {
      {0, 1, 1, {2, 5}}, {0, 2, 1, {4, 9}}, {0, 3, 1, {8, 11}}, {1, 2, 1, {1, 2}}};
  Graph g(4, edges);

  auto cover = g.get_edges(0, {Pred::Cover(4)});
  ASSERT_EQ(cover.size(), 2);
  EXPECT_EQ(cover[0].v, 1);
  EXPECT_EQ(cover[1].v, 2);

  auto left_gt = g.get_edges(0, {Pred::L_gt(3)});
  ASSERT_EQ(left_gt.size(), 2);
  EXPECT_EQ(left_gt[0].v, 2);
  EXPECT_EQ(left_gt[1].v, 3);

  auto custom = g.get_edges(
      0, {Pred::Custom([](const Edge& e) { return e.temporal_info.second <= 9; })});
  ASSERT_EQ(custom.size(), 2);
  EXPECT_EQ(custom[0].v, 1);
  EXPECT_EQ(custom[1].v, 2);
}

namespace {

template <typename Container>
void CheckCombinedIntervalTraversal() {
  using Graph = TemporalGraph<int, TimeInterval, Container>;
  using Edge = typename Graph::Edge;
  using Pred = typename Graph::Predicate;

  parlay::sequence<Edge> edges = {
      {0, 1, 1, {2, 5}}, {0, 2, 1, {4, 9}}, {0, 3, 1, {8, 11}}};
  Graph graph(4, edges);
  const auto to_vertex_two = Pred::Custom([](const Edge& e) { return e.v == 2; });
  const std::vector<std::vector<Pred>> cases = {
      {Pred::Cover(4), to_vertex_two},
      {to_vertex_two, Pred::Cover(4)},
      {Pred::Cover(4), Pred::Cover(8)},
  };

  for (size_t i = 0; i < cases.size(); ++i) {
    SCOPED_TRACE(i);
    std::vector<uintV> serial;
    graph.for_each_edge(0, cases[i],
                        [&](const Edge& e) { serial.push_back(e.v); });
    EXPECT_EQ(serial, (std::vector<uintV>{2}));

    std::atomic<size_t> parallel_count{0};
    std::atomic<uint64_t> parallel_vertices{0};
    graph.for_each_edge_parallel(0, cases[i], [&](const Edge& e) {
      parallel_count.fetch_add(1, std::memory_order_relaxed);
      parallel_vertices.fetch_or(uint64_t{1} << e.v, std::memory_order_relaxed);
    });
    EXPECT_EQ(parallel_count.load(), 1);
    EXPECT_EQ(parallel_vertices.load(), uint64_t{1} << 2);
  }
}

}  // namespace

TEST(TemporalGraphApiTest, IntervalTreeTraversalHonorsCombinedPredicates) {
  CheckCombinedIntervalTraversal<IntervalTreeContainer<int>>();
}

TEST(TemporalGraphApiTest, OptimizedIntervalTreeTraversalHonorsCombinedPredicates) {
  CheckCombinedIntervalTraversal<OptimizedIntervalTreeContainer<int>>();
}

TEST(TemporalGraphApiTest, CPAMTraversalHonorsCombinedPredicates) {
  CheckCombinedIntervalTraversal<CPAMContainer<int>>();
}

TEST(TemporalGraphApiTest, CoverFilterCPAMTraversalHonorsCombinedPredicates) {
  CheckCombinedIntervalTraversal<CoverFilterCPAMContainer<int>>();
}

TEST(TemporalGraphApiTest, NewIntervalContainersAgreeOnStressCases) {
  using RefGraph = TemporalGraph<int, TimeInterval, IntervalTreeContainer<int>>;
  using OptGraph =
      TemporalGraph<int, TimeInterval, OptimizedIntervalTreeContainer<int>>;
  using CfGraph =
      TemporalGraph<int, TimeInterval,
                    CoverFilterCPAMContainer<int, TimeInterval, 64, 16>>;
  using Edge = typename OptGraph::Edge;
  using Pred = typename OptGraph::Predicate;

  std::mt19937 rng(20261231);
  // Covers empty vertex, low-degree CSR fast path (1, 256, 512), hub trees
  // (513, 2500, 6000), degenerate timestamps, identical intervals, and point
  // intervals.
  const uintV n = 10;
  parlay::sequence<Edge> edges;
  auto add_rand = [&](uintV u, size_t cnt, uintT max_t) {
    for (size_t i = 0; i < cnt; ++i) {
      uintT a = static_cast<uintT>(rng() % (max_t + 1));
      uintT b = static_cast<uintT>(rng() % (max_t + 1));
      if (a > b) std::swap(a, b);
      edges.push_back(Edge{u, static_cast<uintV>(rng() % 50000), 1, {a, b}});
    }
  };
  add_rand(1, 1, 50);
  add_rand(2, 256, 200);
  add_rand(3, 512, 500);
  add_rand(4, 513, 500);
  add_rand(5, 2500, 1000);
  add_rand(6, 6000, 5000);
  add_rand(7, 3000, 5);
  for (size_t i = 0; i < 2000; ++i) {
    edges.push_back(Edge{8, static_cast<uintV>(i), 1, {42, 42}});
  }
  for (size_t i = 0; i < 2000; ++i) {
    uintT t = static_cast<uintT>(rng() % 501);
    edges.push_back(Edge{9, static_cast<uintV>(i), 1, {t, t}});
  }

  RefGraph ref_g(n, edges);
  OptGraph opt_g(n, edges);

  // Test CoverFilterCPAMContainer with small fixed W (multiple non-exact +
  // exact singleton windows) and with both dirty-list modes.
  CFCPAMDefaults::W = 400;
  CFCPAMDefaults::store_dirty = true;
  CfGraph cf_dirty_g(n, edges);

  CFCPAMDefaults::store_dirty = false;
  CfGraph cf_nodirty_g(n, edges);

  // Reset defaults cleanly.
  CFCPAMDefaults::W = 0;
  CFCPAMDefaults::store_dirty = true;

  auto assert_extracted_equal = [](const auto& a, const auto& b) {
    ASSERT_EQ(a.n, b.n);
    ASSERT_EQ(a.edges.size(), b.edges.size());
    for (uintV u = 0; u < a.n; ++u) {
      std::vector<uintV> va(a.edges.begin() + a.offsets[u],
                            a.edges.begin() + a.offsets[u + 1]);
      std::vector<uintV> vb(b.edges.begin() + b.offsets[u],
                            b.edges.begin() + b.offsets[u + 1]);
      std::sort(va.begin(), va.end());
      std::sort(vb.begin(), vb.end());
      EXPECT_EQ(va, vb) << "mismatch at u=" << u;
    }
  };

  const std::vector<uintT> test_ts = {0, 1, 2, 5, 41, 42, 43, 100, 500, 2500, 5000, 6000};
  for (uintT t : test_ts) {
    SCOPED_TRACE(t);
    std::vector<Pred> preds{Pred::Cover(t)};
    auto eg_ref = ref_g.extract_graph(preds);
    auto eg_opt = opt_g.extract_graph(preds);
    auto eg_cfd = cf_dirty_g.extract_graph(preds);
    auto eg_cfn = cf_nodirty_g.extract_graph(preds);
    assert_extracted_equal(eg_ref, eg_opt);
    assert_extracted_equal(eg_ref, eg_cfd);
    assert_extracted_equal(eg_ref, eg_cfn);

    for (uintV u = 0; u < n; ++u) {
      const size_t ref_deg = ref_g.num_neighbors(u, preds);
      EXPECT_EQ(opt_g.num_neighbors(u, preds), ref_deg);
      EXPECT_EQ(cf_dirty_g.num_neighbors(u, preds), ref_deg);
      EXPECT_EQ(cf_nodirty_g.num_neighbors(u, preds), ref_deg);

      std::vector<uintV> v_ref, v_opt, v_cf;
      ref_g.for_each_edge(u, preds, [&](const Edge& e) { v_ref.push_back(e.v); });
      std::mutex mu;
      opt_g.for_each_edge_parallel(u, preds, [&](const Edge& e) {
        std::lock_guard<std::mutex> lk(mu);
        v_opt.push_back(e.v);
      });
      cf_dirty_g.for_each_edge_parallel(u, preds, [&](const Edge& e) {
        std::lock_guard<std::mutex> lk(mu);
        v_cf.push_back(e.v);
      });
      std::sort(v_ref.begin(), v_ref.end());
      std::sort(v_opt.begin(), v_opt.end());
      std::sort(v_cf.begin(), v_cf.end());
      EXPECT_EQ(v_opt, v_ref);
      EXPECT_EQ(v_cf, v_ref);
    }
  }

  // Also test Overlap directly on OptimizedIntervalTreeContainer.
  OptimizedIntervalTreeContainer<int> opt_c(n);
  opt_c.init(edges);
  const std::vector<std::pair<uintT, uintT>> ranges = {
      {0, 0}, {0, 5}, {40, 45}, {100, 300}, {490, 510}, {6000, 7000}};
  for (auto [qs, qe] : ranges) {
    for (uintV u = 0; u < n; ++u) {
      std::vector<uintV> expected, got;
      for (const auto& e : edges) {
        if (e.u == u && e.temporal_info.first <= qe &&
            e.temporal_info.second >= qs) {
          expected.push_back(e.v);
        }
      }
      opt_c.for_each_overlap(u, qs, qe, [&](const Edge& e) { got.push_back(e.v); });
      std::sort(expected.begin(), expected.end());
      std::sort(got.begin(), got.end());
      EXPECT_EQ(got, expected);
    }
  }
}
