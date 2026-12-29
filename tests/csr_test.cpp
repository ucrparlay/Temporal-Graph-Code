#include "containers/csr.h"

#include <gtest/gtest.h>

#include "temporal_graph.h"

TEST(TimestampCSR, BasicFunctionality) {
  using W = int;
  using Edge = TemporalTimestampEdge<W>;
  parlay::sequence<Edge> edges = {{0, 1, 10, 5},
                                  {0, 2, 20, 15},
                                  {2, 3, 30, 25},
                                  {3, 4, 40, 35},
                                  {4, 0, 50, 45}};
  TemporalTimestampGraph<W> container(5, edges);
  auto t = container.GetEdges(0);
  EXPECT_EQ(t.size(), 2);
  EXPECT_EQ(t[0], Edge({0, 1, 10, 5}));
  EXPECT_EQ(t[1], Edge({0, 2, 20, 15}));
}

TEST(TimestampCSR, ReadPbbsAdjacencyGraph) {
  using W = int;
  using Edge = TemporalTimestampEdge<W>;
  parlay::chars chars = parlay::to_chars(
      "AdjacencyGraph\n"
      "4\n3\n"        // N=4 M=3
      "0\n3\n3\n3\n"  // only node 0 has 3 edges
      "1\n2\n3");     // node 0 is connected to 1, 2, 3
  CSR<W, Timestamp> csr(4);
  csr.ReadFromPbbs(chars);
  ASSERT_EQ(csr.n, 4);
  ASSERT_EQ(csr.num_edges(), 3);
  EXPECT_EQ(csr.GetEdges(0).size(), 3);
  EXPECT_TRUE(csr.GetEdges(1).empty());
  EXPECT_TRUE(csr.GetEdges(2).empty());
  EXPECT_TRUE(csr.GetEdges(3).empty());
  EXPECT_EQ(csr.GetEdges(0)[0].v, 1);
  EXPECT_EQ(csr.GetEdges(0)[1].v, 2);
  EXPECT_EQ(csr.GetEdges(0)[2].v, 3);
}

TEST(TimestampCSR, ReadPbbsWeightedAdjacencyGraph) {
  using W = int;
  using Edge = TemporalTimestampEdge<W>;
  parlay::chars chars = parlay::to_chars(
      "WeightedAdjacencyGraph\n"
      "4\n3\n"        // N=4 M=3
      "0\n2\n3\n3\n"  // only node 0 has 2 edges, node 1 has 1 edge
      "1\n2\n3\n"     // node 0 is connected to 1, 2, node 1 connected to 3
      "4\n5\n7\n");   // edges have weights of 4, 5, 7 respectively
  CSR<W, Timestamp> csr(4);
  csr.ReadFromPbbs(chars);
  ASSERT_EQ(csr.n, 4);
  ASSERT_EQ(csr.num_edges(), 3);
  EXPECT_EQ(csr.GetEdges(0).size(), 2);
  EXPECT_EQ(csr.GetEdges(1).size(), 1);
  EXPECT_TRUE(csr.GetEdges(2).empty());
  EXPECT_TRUE(csr.GetEdges(3).empty());
  EXPECT_EQ(csr.GetEdges(0)[0].v, 1);
  EXPECT_EQ(csr.GetEdges(0)[1].v, 2);
  EXPECT_EQ(csr.GetEdges(1)[0].v, 3);
  EXPECT_EQ(csr.GetEdges(0)[0].w, 4);
  EXPECT_EQ(csr.GetEdges(0)[1].w, 5);
  EXPECT_EQ(csr.GetEdges(1)[0].w, 7);
}
