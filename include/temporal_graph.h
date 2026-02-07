#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <algorithm>
#include <fstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "csr.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "predicate.h"
#include "temporal_edge.h"
#include "types.h"

using VertexSet = parlay::sequence<uintV>;
template <typename Edge>
using EdgeSet = parlay::sequence<Edge>;

template <typename Weight, typename TemporalInfo,
          typename Container = CSR<Weight, TemporalInfo>>
class TemporalGraph {
 public:
  using Edge = TemporalEdge<Weight, TemporalInfo>;
  using Predicate = TemporalPredicate<TemporalInfo, Edge>;
  using PredicateKind = typename Predicate::Kind;

  explicit TemporalGraph(uintV n) : n_(n), container_(n) {}

  TemporalGraph(uintV n, const EdgeSet<Edge>& edges) : n_(n), container_(n) {
    container_.init(edges);
  }

  uintV num_vertices() const { return n_; }

  size_t num_edges() const { return container_.num_edges(); }

  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    return container_.num_neighbors(u, predicates);
  }

  EdgeSet<Edge> get_edges(uintV u, const std::vector<Predicate>& predicates) const {
    return container_.query(u, predicates);
  }

  EdgeSet<Edge> get_edges(uintV u) const { return container_.get_edges(u); }

  template <typename Func>
  auto vertex_map(const VertexSet& vertex_set, Func func) const
      -> parlay::sequence<std::decay_t<decltype(func(uintV{}))>> {
    using Out = std::decay_t<decltype(func(uintV{}))>;
    return parlay::map(vertex_set, [&](uintV u) { return static_cast<Out>(func(u)); });
  }

  template <typename Func>
  auto edge_map(const EdgeSet<Edge>& edge_set, Func func) const
      -> parlay::sequence<std::decay_t<decltype(func(std::declval<Edge>()))>> {
    using Out = std::decay_t<decltype(func(std::declval<Edge>()))>;
    return parlay::map(edge_set,
                       [&](const Edge& e) { return static_cast<Out>(func(e)); });
  }

  std::vector<PredicateKind> supported_predicates() const {
    return container_.supported_predicates();
  }

  // Compatibility wrappers with previous API names.
  EdgeSet<Edge> GetEdges(uintV u) const { return get_edges(u); }

  template <typename Fn>
  EdgeSet<Edge> GetEdges(uintV u, Fn f) const {
    auto all = get_edges(u);
    return parlay::filter(all, f);
  }

  void ReadFromPbbsFile(const std::string& filename) {
    container_.ReadFromPbbsFile(filename);
    n_ = container_.num_vertices();
  }

 private:
  uintV n_;
  Container container_;
};

template <typename Weight>
using DefaultTemporalTimestampContainer = CSR<Weight, Timestamp>;

template <typename Weight,
          typename Container = DefaultTemporalTimestampContainer<Weight>>
using TemporalTimestampGraph = TemporalGraph<Weight, Timestamp, Container>;

template <typename Weight, typename Container = CSR<Weight, TimeInterval>>
using TemporalIntervalGraphGeneric = TemporalGraph<Weight, TimeInterval, Container>;

template <typename T = int>
std::pair<uintV, parlay::sequence<TemporalEdge<int, uintT>>> ReadTemporalGraphFromTxt(
    const std::string& filename) {
  std::ifstream ifs(filename);
  uintV u, v;
  uintT timestamp;
  parlay::sequence<TemporalEdge<int, uintT>> edges;
  uintV n = 0;
  while (ifs >> u >> v >> timestamp) {
    edges.push_back({u, v, 1, timestamp});
    n = std::max(n, std::max(u, v) + 1);
  }
  parlay::sort_inplace(edges, [](const auto& a, const auto& b) {
    return a.temporal_info < b.temporal_info;
  });
  return std::make_pair(n, edges);
}

#endif  // TEMPORAL_GRAPH_H_
