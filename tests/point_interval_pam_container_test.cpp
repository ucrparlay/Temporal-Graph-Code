#include "temp/point_interval_pam_container.h"

#include <gtest/gtest.h>

#include "debug.h"
#include "temporal_graph.h"

template <typename W>
parlay::sequence<TemporalTimestampEdge<W>> RandomTemporalTimestampEdges(
    size_t n, size_t m, int seed = 0) {
  constexpr int mul = 1e9 + 7;
  constexpr int MAX_WEIGHT = 1 << 10;
  constexpr int MAX_TIME = 1 << 16;
  auto edgelist = parlay::sequence<TemporalTimestampEdge<W>>::uninitialized(m);
  parlay::parallel_for(0, m, [&](size_t i) {
    uintV u = parlay::hash32(seed * mul + i * 4) % n;
    uintV v = parlay::hash32(seed * mul + i * 4 + 1) % n;
    W w = parlay::hash32(seed * mul + i * 4 + 2) % MAX_WEIGHT;
    uintT t = parlay::hash32(seed * mul + i * 4 + 3) % MAX_TIME;
    edgelist[i] = {u, v, w, t};
  });
  return edgelist;
}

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

TEST(PointIntervalPamContainerTest, TemporalGraphWithPamContainer) {
  using W = int;
  int n = 100, m = 500;
  parlay::sequence<TemporalTimestampEdge<W>> E =
      RandomTemporalTimestampEdges<W>(n, m);

  TemporalTimestampGraph<W> csr_graph(n, E);
  TemporalTimestampGraph<W, PointIntervalPamContainer<W>> pam_graph(n, E);

  ASSERT_EQ(pam_graph.num_vertices(), static_cast<uintV>(n));
  ASSERT_EQ(pam_graph.num_edges(), csr_graph.num_edges());
}
