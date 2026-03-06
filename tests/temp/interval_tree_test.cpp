#include "interval_tree.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

#include "temporal_interval_graph.h"

namespace {

using Edge = TemporalIntervalEdge<int>;

static bool EdgeLess(const Edge& a, const Edge& b) {
  if (a.u != b.u) return a.u < b.u;
  if (a.v != b.v) return a.v < b.v;
  if (a.st != b.st) return a.st < b.st;
  if (a.ed != b.ed) return a.ed < b.ed;
  return a.info < b.info;
}

static std::vector<Edge> ToSortedVec(const parlay::sequence<Edge>& s) {
  std::vector<Edge> v(s.begin(), s.end());
  std::sort(v.begin(), v.end(), EdgeLess);
  return v;
}

static std::vector<Edge> BruteStab(const parlay::sequence<Edge>& edges,
                                   uintT t) {
  std::vector<Edge> out;
  for (const auto& e : edges)
    if (e.st <= t && t <= e.ed) out.push_back(e);
  std::sort(out.begin(), out.end(), EdgeLess);
  return out;
}

static std::vector<Edge> BruteOverlap(const parlay::sequence<Edge>& edges,
                                      uintT qs, uintT qe) {
  std::vector<Edge> out;
  for (const auto& e : edges)
    if (e.st <= qe && qs <= e.ed) out.push_back(e);
  std::sort(out.begin(), out.end(), EdgeLess);
  return out;
}

}  // namespace

TEST(IntervalTreeTest, MatchesBruteForce) {
  constexpr uintT T = 100;
  constexpr size_t M = 200;

  std::mt19937 rng(42);
  std::uniform_int_distribution<uintT> dist_t(0, T - 1);
  std::uniform_int_distribution<uintT> dist_len(0, 20);
  std::uniform_int_distribution<uintV> dist_v(0, 50);

  parlay::sequence<Edge> edges;
  edges.reserve(M);
  for (size_t i = 0; i < M; i++) {
    uintT st = dist_t(rng);
    uintT ed = st + dist_len(rng);
    if (ed >= T) ed = T - 1;
    edges.push_back(Edge{0, dist_v(rng), st, ed, static_cast<int>(i)});
  }

  CenteredIntervalTree<Edge> tree(edges);
  ASSERT_EQ(tree.size(), edges.size());

  for (uintT t = 0; t < T; t++) {
    auto got = ToSortedVec(tree.Stab(t));
    auto exp = BruteStab(edges, t);
    EXPECT_EQ(got, exp) << "t=" << t;
  }

  for (int rep = 0; rep < 200; rep++) {
    uintT a = dist_t(rng), b = dist_t(rng);
    uintT qs = std::min(a, b), qe = std::max(a, b);
    auto got = ToSortedVec(tree.Overlap(qs, qe));
    auto exp = BruteOverlap(edges, qs, qe);
    EXPECT_EQ(got, exp) << "qs=" << qs << " qe=" << qe;
  }
}
