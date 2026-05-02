#include "../benchmark/algorithms/algo/bfs.h"

#include <gtest/gtest.h>

#include "temporal_graph.h"

// Demonstrate some basic assertions.
TEST(BFSTest, BasicAssertions) {
  typedef TemporalTimestampGraph<int> Graph;

  parlay::sequence<Graph::Edge> edges;
  Graph::Edge e;
  e.u = 0, e.v = 1;
  edges.push_back(e);
  e.u = 1, e.v = 2;
  edges.push_back(e);
  Graph G(3, edges);

  auto res = BFS(0, G);
  parlay::sequence<parlay::sequence<uintV>> expect{{0}, {1}, {2}};
  EXPECT_EQ(res, expect);
}
