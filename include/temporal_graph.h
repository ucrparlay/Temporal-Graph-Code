#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <utility>

#include "csr.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "temporal_edge.h"
#include "types.h"

template <typename Weight, typename TemporalInfo>
class TemporalGraph {
 public:
  using Edge = TemporalEdge<Weight, TemporalInfo>;

  uintV n;

  TemporalGraph(uintV n) : n(n) {};
  virtual uintV num_vertices() const = 0;
  virtual size_t num_edges() const = 0;
};

template <typename Weight>
using DefaultTemporalTimestampContainer = CSR<Weight, Timestamp>;

template <typename Weight,
          typename Container = DefaultTemporalTimestampContainer<Weight>>
class TemporalTimestampGraph : public TemporalGraph<Weight, Timestamp> {
 public:
  using typename TemporalGraph<Weight, Timestamp>::Edge;

  explicit TemporalTimestampGraph(uintV n)
      : TemporalGraph<Weight, Timestamp>(n), container_(n) {}
  explicit TemporalTimestampGraph(uintV n, const parlay::sequence<Edge>& edges)
      : TemporalGraph<Weight, Timestamp>(n), container_(n) {
    container_.Init(edges);
  }

  parlay::sequence<Edge> GetEdges(uintV u) const {
    return container_.GetEdges(u);
  }

  void ReadFromPbbsFile(const std::string& filename) {
    container_.ReadFromPbbsFile(filename);
  }

  // TODO: remove (just filter out what you want)
  template <typename Predicate>
  parlay::sequence<Edge> GetEdges(uintV u, Predicate f) const {
    auto edges = container_.GetEdges(u);
    return parlay::filter(edges, f);
  }

  uintV num_vertices() const override { return this->n; }

  size_t num_edges() const override { return container_.num_edges(); }

 private:
  Container container_;
};

template <typename T = int>
std::pair<uintV, parlay::sequence<TemporalEdge<int, uintT>>>
ReadTemporalGraphFromTxt(const std::string& filename) {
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
