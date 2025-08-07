#include "point_interval_pam_container.h"

#include <gtest/gtest.h>

#include "debug.h"
#include "temporal_graph.h"

TEST(PointIntervalPamContainerTest, BasicFunctionality) {
  using W = int;
  PointIntervalPamContainer<W> container(5);
  using Edge = TemporalTimestampEdge<W>;
  parlay::sequence<Edge> edges = {{0, 1, 10, 5},
                                  {0, 2, 20, 15},
                                  {2, 3, 30, 25},
                                  {3, 4, 40, 35},
                                  {4, 0, 50, 45}};
  auto new_container = container.BatchInsert(edges);
  auto t = new_container.GetEdges(0);
  EXPECT_EQ(t.size(), 2);
  EXPECT_EQ(t[0], Edge({0, 1, 10, 5}));
  EXPECT_EQ(t[1], Edge({0, 2, 20, 15}));
}

TEST(PointIntervalPamContainerTest, CompareCSR) {
  using W = int;
  int n = 100, m = 500;
  parlay::sequence<TemporalTimestampEdge<W>> E =
      RandomTemporalTimestampEdges<W>(n, m);
  TemporalTimestampGraph<W> csr(n, E);
  PointIntervalPamContainer<W> pam(n);
  pam = pam.BatchInsert(E);
  ASSERT_EQ(E.size(), m);
  for (int i = 0; i < n; ++i) {
    ASSERT_EQ(pam.GetEdges(i), csr.GetEdges(i));
  }
}
