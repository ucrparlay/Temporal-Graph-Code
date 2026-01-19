#ifndef TEMPORAL_INTERVAL_GRAPH_H_
#define TEMPORAL_INTERVAL_GRAPH_H_

#include <type_traits>

#include "interval_tree.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

// Static interval-edge temporal graph.
//
// Each directed edge (u -> v) carries a closed active interval [st, ed]
// (inclusive) and a payload Info. For each vertex u we build a centered
// interval tree over its outgoing edges.

template <typename Info>
struct TemporalIntervalEdge {
  uintV u;
  uintV v;
  uintT st;
  uintT ed;
  Info info;

  bool operator==(const TemporalIntervalEdge& o) const {
    return u == o.u && v == o.v && st == o.st && ed == o.ed && info == o.info;
  }
};

template <typename Info>
class TemporalIntervalGraph {
 public:
  using Edge = TemporalIntervalEdge<Info>;

  explicit TemporalIntervalGraph(uintV n) : n_(n), trees_(n) {}

  TemporalIntervalGraph(uintV n, const parlay::sequence<Edge>& edges,
                        bool bidirectional = false)
      : n_(n) {
    BuildFromEdges(edges, bidirectional);
  }

  uintV num_vertices() const { return n_; }
  uintV num_edges() const { return m_; }

  // ------------------------
  // Shared API (visitor style)
  // ------------------------
  template <typename Predicate, typename Visitor>
  void GetNeighbors(uintV u, Predicate f, Visitor g) const {
    trees_[u].ForEach(f, g);
  }

  template <typename Predicate, typename Visitor>
  void GetNeighborsAt(uintV u, uintT t, Predicate f, Visitor g) const {
    trees_[u].Stab(t, f, g);
  }

  template <typename Predicate, typename Visitor>
  void GetNeighborsIn(uintV u, uintT qs, uintT qe, Predicate f,
                      Visitor g) const {
    trees_[u].Overlap(qs, qe, f, g);
  }

  // ------------------------
  // filter + apply mapper + collect
  // ------------------------
  template <typename Predicate, typename Mapper>
  auto MapNeighbors(uintV u, Predicate f, Mapper g) const
      -> parlay::sequence<std::decay_t<decltype(g(std::declval<Edge>()))>> {
    using Out = std::decay_t<decltype(g(std::declval<Edge>()))>;
    parlay::sequence<Out> out;
    GetNeighbors(u, f, [&](const Edge& e) { out.push_back(g(e)); });
    return out;
  }

  template <typename Predicate, typename Mapper>
  auto MapNeighborsAt(uintV u, uintT t, Predicate f, Mapper g) const
      -> parlay::sequence<std::decay_t<decltype(g(std::declval<Edge>()))>> {
    using Out = std::decay_t<decltype(g(std::declval<Edge>()))>;
    parlay::sequence<Out> out;
    GetNeighborsAt(u, t, f, [&](const Edge& e) { out.push_back(g(e)); });
    return out;
  }

  template <typename Predicate, typename Mapper>
  auto MapNeighborsIn(uintV u, uintT qs, uintT qe, Predicate f, Mapper g) const
      -> parlay::sequence<std::decay_t<decltype(g(std::declval<Edge>()))>> {
    using Out = std::decay_t<decltype(g(std::declval<Edge>()))>;
    parlay::sequence<Out> out;
    GetNeighborsIn(u, qs, qe, f, [&](const Edge& e) { out.push_back(g(e)); });
    return out;
  }

  // ------------------------
  // Convenience: return edges by value
  // ------------------------
  template <typename Predicate>
  parlay::sequence<Edge> GetNeighbors(uintV u, Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighbors(u, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighbors(uintV u) const {
    return GetNeighbors(u, [](const Edge&) { return true; });
  }

  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsAt(uintV u, uintT t, Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighborsAt(u, t, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighborsAt(uintV u, uintT t) const {
    return GetNeighborsAt(u, t, [](const Edge&) { return true; });
  }

  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsIn(uintV u, uintT qs, uintT qe,
                                        Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighborsIn(u, qs, qe, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighborsIn(uintV u, uintT qs, uintT qe) const {
    return GetNeighborsIn(u, qs, qe, [](const Edge&) { return true; });
  }

 private:
  uintV n_ = 0;
  uintV m_ = 0;
  parlay::sequence<CenteredIntervalTree<Edge>> trees_;

  void BuildFromEdges(const parlay::sequence<Edge>& edges, bool bidirectional) {
    parlay::sequence<Edge> all_edges;
    all_edges.reserve(bidirectional ? 2 * edges.size() : edges.size());
    for (const auto& e : edges) {
      all_edges.push_back(e);
      if (bidirectional)
        all_edges.push_back(Edge{e.v, e.u, e.st, e.ed, e.info});
    }
    m_ = static_cast<uintV>(all_edges.size());

    parlay::sort_inplace(all_edges, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) return a.u < b.u;
      if (a.st != b.st) return a.st < b.st;
      if (a.ed != b.ed) return a.ed < b.ed;
      return a.v < b.v;
    });

    trees_ = parlay::sequence<CenteredIntervalTree<Edge>>(n_);

    parlay::sequence<size_t> begin(n_ + 1);
    size_t idx = 0;
    for (uintV u = 0; u < n_; u++) {
      while (idx < all_edges.size() && all_edges[idx].u < u) idx++;
      begin[u] = idx;
      while (idx < all_edges.size() && all_edges[idx].u == u) idx++;
    }
    begin[n_] = all_edges.size();

    parlay::parallel_for(0, n_, [&](size_t u) {
      size_t l = begin[u];
      size_t r = begin[u + 1];
      if (l >= r) {
        trees_[u].Build(parlay::sequence<Edge>());
        return;
      }
      parlay::sequence<Edge> local(r - l);
      parlay::copy(all_edges.cut(l, r), local);
      trees_[u].Build(local);
    });
  }
};

#endif  // TEMPORAL_INTERVAL_GRAPH_H_
