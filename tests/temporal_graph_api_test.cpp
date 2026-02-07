#include "temporal_graph.h"

#include <gtest/gtest.h>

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
