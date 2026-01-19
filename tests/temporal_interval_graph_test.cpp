#include "temporal_interval_graph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

namespace {

using Edge = TemporalIntervalEdge<int>;

static bool EdgeLess(const Edge& a, const Edge& b) {
  if (a.u != b.u) return a.u < b.u;
  if (a.v != b.v) return a.v < b.v;
  if (a.st != b.st) return a.st < b.st;
  if (a.ed != b.ed) return a.ed < b.ed;
  return a.info < b.info;
}

static std::vector<Edge> SortVec(std::vector<Edge> v) {
  std::sort(v.begin(), v.end(), EdgeLess);
  return v;
}

static std::vector<Edge> BruteStabU(const parlay::sequence<Edge>& edges,
                                    uintV u, uintT t) {
  std::vector<Edge> out;
  for (const auto& e : edges)
    if (e.u == u && e.st <= t && t <= e.ed) out.push_back(e);
  return SortVec(std::move(out));
}

static std::vector<Edge> BruteOverlapU(const parlay::sequence<Edge>& edges,
                                       uintV u, uintT qs, uintT qe) {
  std::vector<Edge> out;
  for (const auto& e : edges)
    if (e.u == u && e.st <= qe && qs <= e.ed) out.push_back(e);
  return SortVec(std::move(out));
}

static std::vector<Edge> ToSortedVec(const parlay::sequence<Edge>& s) {
  return SortVec(std::vector<Edge>(s.begin(), s.end()));
}

}  // namespace

TEST(TemporalIntervalGraphTest, MatchesBruteForce) {
  constexpr uintV n = 50;
  constexpr uintT T = 256;
  constexpr size_t M = 2000;

  std::mt19937 rng(7);
  std::uniform_int_distribution<uintV> dist_u(0, n - 1);
  std::uniform_int_distribution<uintV> dist_v(0, n - 1);
  std::uniform_int_distribution<uintT> dist_t(0, T - 1);
  std::uniform_int_distribution<uintT> dist_len(0, 40);

  parlay::sequence<Edge> edges;
  edges.reserve(M);
  for (size_t i = 0; i < M; i++) {
    uintV u = dist_u(rng);
    uintV v = dist_v(rng);
    uintT st = dist_t(rng);
    uintT ed = st + dist_len(rng);
    if (ed >= T) ed = T - 1;
    edges.push_back(Edge{u, v, st, ed, static_cast<int>(i)});
  }

  TemporalIntervalGraph<int> G(n, edges, /*bidirectional=*/false);
  ASSERT_EQ(G.num_vertices(), n);
  ASSERT_EQ(G.num_edges(), edges.size());

  for (int rep = 0; rep < 200; rep++) {
    uintV u = dist_u(rng);
    uintT t = dist_t(rng);
    EXPECT_EQ(ToSortedVec(G.GetNeighborsAt(u, t)), BruteStabU(edges, u, t));
  }

  for (int rep = 0; rep < 200; rep++) {
    uintV u = dist_u(rng);
    uintT a = dist_t(rng), b = dist_t(rng);
    uintT qs = std::min(a, b), qe = std::max(a, b);
    EXPECT_EQ(ToSortedVec(G.GetNeighborsIn(u, qs, qe)),
              BruteOverlapU(edges, u, qs, qe));
  }

  // Predicate + visitor
  for (int rep = 0; rep < 50; rep++) {
    uintV u = dist_u(rng);
    std::vector<Edge> got;
    G.GetNeighbors(
        u, [](const Edge& e) { return (e.info % 2) == 0; },
        [&](const Edge& e) { got.push_back(e); });
    got = SortVec(std::move(got));

    std::vector<Edge> exp;
    for (const auto& e : edges)
      if (e.u == u && (e.info % 2) == 0) exp.push_back(e);
    exp = SortVec(std::move(exp));
    EXPECT_EQ(got, exp);
  }
}
