#include <gtest/gtest.h>

#include "temporal_graph.h"
#include "../benchmark/bfs.h"

// Demonstrate some basic assertions.
TEST(BFSTest, BasicAssertions) {
  typedef TemporalTimestampGraph<int> Graph;
  Graph G(3);
  Graph::Edge e;
  e.u = 0, e.v = 1;
  G.AddEdge(e);
  e.u = 1, e.v = 2;
  G.AddEdge(e);

  auto res = BFS(0, G);
  parlay::sequence<parlay::sequence<int>> expect {{0}, {1}, {2}};
  EXPECT_EQ(res, expect);
}
