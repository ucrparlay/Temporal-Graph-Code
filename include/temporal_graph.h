#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <set>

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
  virtual uintV num_edges() const = 0;
};

template <typename Weight>
class TemporalTimestampGraph : public TemporalGraph<Weight, Timestamp> {
 public:
  using typename TemporalGraph<Weight, Timestamp>::Edge;

  explicit TemporalTimestampGraph(uintV n)
      : TemporalGraph<Weight, Timestamp>(n) {};
  explicit TemporalTimestampGraph(uintV n, const parlay::sequence<Edge>& edges)
      : TemporalGraph<Weight, Timestamp>(n), csr(n, edges) {}

  parlay::sequence<Edge> GetEdges(uintV u) const { return csr.GetEdges(u); }

  void ReadFromPbbsFile(const std::string& filename) {
    csr.ReadFromPbbsFile(filename);
  }

  // TODO: remove (just filter out what you want)
  template <typename Predicate>
  parlay::sequence<Edge> GetEdges(uintV u, Predicate f) const {
    auto edges = csr.GetEdges(u);
    return parlay::filter(edges, f);
  }

  uintV num_vertices() const override { return csr.n; }
  uintV num_edges() const override { return csr.m(); }

 private:
  CSR<Weight, Timestamp> csr;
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
