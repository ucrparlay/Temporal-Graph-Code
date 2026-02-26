#ifndef TEMPORAL_INTERVAL_GRAPH_H_
#define TEMPORAL_INTERVAL_GRAPH_H_

#include <cassert>
#include <type_traits>
#include <utility>

#include "interval_tree.h"
#include "io.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

// Static interval-edge temporal graph.
//
// Each directed edge (u -> v) carries a closed active interval [st, ed]
// (inclusive) and a payload Info. For each vertex u we build a centered
// interval tree over its outgoing edges.
//
// In addition to the interval-tree query API, we also maintain an adjacency
// list (sorted) to enable brute-force and hybrid baselines.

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

  // A lightweight static CSR snapshot (outgoing adjacency only).
  // offsets has size n+1, edges has size m_t.
  struct StaticCSR {
    uintV n = 0;
    parlay::sequence<size_t> offsets;
    parlay::sequence<uintV> edges;
    size_t m() const { return edges.size(); }
  };

  explicit TemporalIntervalGraph(uintV n) : n_(n), trees_(n), adj_(n) {}

  TemporalIntervalGraph(uintV n, const parlay::sequence<Edge>& edges,
                        bool bidirectional = false)
      : n_(n) {
    BuildFromEdges(edges, bidirectional);
  }

  uintV num_vertices() const { return n_; }
  uintV num_edges() const { return m_; }

  // Outgoing degree in the base graph (ignoring time/predicate).
  size_t out_degree_all(uintV u) const { return adj_[u].size(); }

  // ------------------------
  // Interval-tree API (visitor style)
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
  // Brute-force API (scan adjacency list)
  // ------------------------
  template <typename Predicate, typename Visitor>
  void GetNeighborsBruteforce(uintV u, Predicate f, Visitor g) const {
    for (const auto& e : adj_[u]) {
      if (f(e)) g(e);
    }
  }

  template <typename Predicate, typename Visitor>
  void GetNeighborsAtBruteforce(uintV u, uintT t, Predicate f,
                                Visitor g) const {
    for (const auto& e : adj_[u]) {
      if (e.st <= t && t <= e.ed && f(e)) g(e);
    }
  }

  template <typename Predicate, typename Visitor>
  void GetNeighborsInBruteforce(uintV u, uintT qs, uintT qe, Predicate f,
                                Visitor g) const {
    if (qs > qe) return;
    for (const auto& e : adj_[u]) {
      if (e.st <= qe && qs <= e.ed && f(e)) g(e);
    }
  }

  // ------------------------
  // Hybrid API (switch brute/tree based on base out-degree)
  //   deg(u) <= thr  -> brute
  //   deg(u) >  thr  -> interval tree
  // ------------------------
  template <typename Predicate, typename Visitor>
  void GetNeighborsAtHybrid(uintV u, uintT t, Predicate f, Visitor g,
                            size_t degree_threshold) const {
    if (adj_[u].size() <= degree_threshold) {
      GetNeighborsAtBruteforce(u, t, f, g);
    } else {
      GetNeighborsAt(u, t, f, g);
    }
  }

  template <typename Predicate, typename Visitor>
  void GetNeighborsInHybrid(uintV u, uintT qs, uintT qe, Predicate f, Visitor g,
                            size_t degree_threshold) const {
    if (adj_[u].size() <= degree_threshold) {
      GetNeighborsInBruteforce(u, qs, qe, f, g);
    } else {
      GetNeighborsIn(u, qs, qe, f, g);
    }
  }

  // ------------------------
  // filter + apply mapper + collect (interval-tree)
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

  // Brute-force convenience
  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsBruteforce(uintV u, Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighborsBruteforce(u, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighborsBruteforce(uintV u) const {
    return GetNeighborsBruteforce(u, [](const Edge&) { return true; });
  }

  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsAtBruteforce(uintV u, uintT t,
                                                  Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighborsAtBruteforce(u, t, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighborsAtBruteforce(uintV u, uintT t) const {
    return GetNeighborsAtBruteforce(u, t, [](const Edge&) { return true; });
  }

  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsInBruteforce(uintV u, uintT qs, uintT qe,
                                                  Predicate f) const {
    parlay::sequence<Edge> out;
    GetNeighborsInBruteforce(u, qs, qe, f,
                             [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> GetNeighborsInBruteforce(uintV u, uintT qs,
                                                  uintT qe) const {
    return GetNeighborsInBruteforce(u, qs, qe,
                                    [](const Edge&) { return true; });
  }

  // Hybrid convenience
  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsAtHybrid(uintV u, uintT t, Predicate f,
                                              size_t degree_threshold) const {
    parlay::sequence<Edge> out;
    GetNeighborsAtHybrid(
        u, t, f, [&](const Edge& e) { out.push_back(e); }, degree_threshold);
    return out;
  }
  parlay::sequence<Edge> GetNeighborsAtHybrid(uintV u, uintT t,
                                              size_t degree_threshold) const {
    return GetNeighborsAtHybrid(
        u, t, [](const Edge&) { return true; }, degree_threshold);
  }

  template <typename Predicate>
  parlay::sequence<Edge> GetNeighborsInHybrid(uintV u, uintT qs, uintT qe,
                                              Predicate f,
                                              size_t degree_threshold) const {
    parlay::sequence<Edge> out;
    GetNeighborsInHybrid(
        u, qs, qe, f, [&](const Edge& e) { out.push_back(e); },
        degree_threshold);
    return out;
  }
  parlay::sequence<Edge> GetNeighborsInHybrid(uintV u, uintT qs, uintT qe,
                                              size_t degree_threshold) const {
    return GetNeighborsInHybrid(
        u, qs, qe, [](const Edge&) { return true; }, degree_threshold);
  }

  // ------------------------
  // Snapshot export (temporal -> static), in-memory CSR
  // ------------------------
  template <typename Predicate>
  StaticCSR ExportCSRAt(uintT t, Predicate pred) const {
    StaticCSR csr;
    csr.n = n_;

    // degree count
    auto deg = parlay::sequence<size_t>::uninitialized(n_);
    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = static_cast<uintV>(uu);
      size_t cnt = 0;
      GetNeighborsAt(u, t, pred, [&](const Edge&) { cnt++; });
      deg[u] = cnt;
    });

    // prefix sums -> offsets
    csr.offsets = parlay::sequence<size_t>(n_ + 1);
    csr.offsets[0] = 0;
    for (uintV u = 0; u < n_; u++) {
      csr.offsets[u + 1] = csr.offsets[u] + deg[u];
    }

    // fill adjacency
    const size_t m_t = csr.offsets[n_];
    csr.edges = parlay::sequence<uintV>::uninitialized(m_t);
    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = static_cast<uintV>(uu);
      size_t write = csr.offsets[u];
      GetNeighborsAt(u, t, pred,
                     [&](const Edge& e) { csr.edges[write++] = e.v; });
      assert(write == csr.offsets[u + 1]);
    });

    return csr;
  }

  StaticCSR ExportCSRAt(uintT t) const {
    return ExportCSRAt(t, [](const Edge&) { return true; });
  }
  // onepass
  template <typename Predicate>
  StaticCSR ExportCSRAtOnePass(uintT t, Predicate pred) const {
    StaticCSR csr;
    csr.n = n_;

    // tmp adjacency per u (only v stored -> much smaller than Edge)
    parlay::sequence<parlay::sequence<uintV>> tmp(n_);

    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = (uintV)uu;
      parlay::sequence<uintV> local;
      // Optional: reserve heuristic
      local.reserve(16);
      GetNeighborsAt(u, t, pred, [&](const Edge& e) { local.push_back(e.v); });
      tmp[u] = std::move(local);
    });

    csr.offsets = parlay::sequence<size_t>(n_ + 1);
    csr.offsets[0] = 0;
    for (uintV u = 0; u < n_; u++) {
      csr.offsets[u + 1] = csr.offsets[u] + tmp[u].size();
    }

    const size_t m_t = csr.offsets[n_];
    csr.edges = parlay::sequence<uintV>::uninitialized(m_t);

    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t write = csr.offsets[u];
      auto& local = tmp[u];
      for (size_t i = 0; i < local.size(); i++) {
        csr.edges[write + i] = local[i];
      }
    });

    return csr;
  }

  // Brute-force snapshot export.
  template <typename Predicate>
  StaticCSR ExportCSRAtBruteforce(uintT t, Predicate pred) const {
    StaticCSR csr;
    csr.n = n_;

    auto deg = parlay::sequence<size_t>::uninitialized(n_);
    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = static_cast<uintV>(uu);
      size_t cnt = 0;
      GetNeighborsAtBruteforce(u, t, pred, [&](const Edge&) { cnt++; });
      deg[u] = cnt;
    });

    csr.offsets = parlay::sequence<size_t>(n_ + 1);
    csr.offsets[0] = 0;
    for (uintV u = 0; u < n_; u++) {
      csr.offsets[u + 1] = csr.offsets[u] + deg[u];
    }

    const size_t m_t = csr.offsets[n_];
    csr.edges = parlay::sequence<uintV>::uninitialized(m_t);
    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = static_cast<uintV>(uu);
      size_t write = csr.offsets[u];
      GetNeighborsAtBruteforce(
          u, t, pred, [&](const Edge& e) { csr.edges[write++] = e.v; });
      assert(write == csr.offsets[u + 1]);
    });

    return csr;
  }
  StaticCSR ExportCSRAtBruteforce(uintT t) const {
    return ExportCSRAtBruteforce(t, [](const Edge&) { return true; });
  }

 private:
  uintV n_ = 0;
  uintV m_ = 0;
  parlay::sequence<CenteredIntervalTree<Edge>> trees_;
  // Outgoing adjacency list per vertex (sorted by BuildFromEdges order).
  parlay::sequence<parlay::sequence<Edge>> adj_;

  void BuildFromEdges(const parlay::sequence<Edge>& edges, bool bidirectional) {
    parlay::sequence<Edge> all_edges;
    all_edges.reserve(bidirectional ? 2 * edges.size() : edges.size());
    for (const auto& e : edges) {
      all_edges.push_back(e);
      if (bidirectional) {
        all_edges.push_back(Edge{e.v, e.u, e.st, e.ed, e.info});
      }
    }
    m_ = static_cast<uintV>(all_edges.size());

    parlay::sort_inplace(all_edges, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) return a.u < b.u;
      if (a.st != b.st) return a.st < b.st;
      if (a.ed != b.ed) return a.ed < b.ed;
      return a.v < b.v;
    });

    trees_ = parlay::sequence<CenteredIntervalTree<Edge>>(n_);
    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);

    parlay::sequence<size_t> begin(n_ + 1);
    size_t idx = 0;
    for (uintV u = 0; u < n_; u++) {
      while (idx < all_edges.size() && all_edges[idx].u < u) idx++;
      begin[u] = idx;
      while (idx < all_edges.size() && all_edges[idx].u == u) idx++;
    }
    begin[n_] = all_edges.size();

    parlay::parallel_for(0, n_, [&](size_t uu) {
      uintV u = static_cast<uintV>(uu);
      size_t l = begin[u];
      size_t r = begin[u + 1];
      if (l >= r) {
        adj_[u] = parlay::sequence<Edge>();
        trees_[u].Build(adj_[u]);
        return;
      }
      parlay::sequence<Edge> local(r - l);
      parlay::copy(all_edges.cut(l, r), local);
      adj_[u] = std::move(local);
      trees_[u].Build(adj_[u]);
    });
  }
};

#endif  // TEMPORAL_INTERVAL_GRAPH_H_
