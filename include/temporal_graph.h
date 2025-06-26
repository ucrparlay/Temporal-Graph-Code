#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <set>

#include "csr.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

template <typename Weight, typename TemporalInfo>
class TemporalEdge {
 public:
  uintV u;   // from
  uintV v;   // to
  Weight w;  // weight
  TemporalInfo temporal_info;

  operator std::string() const {
    return "TemporalEdge(" + std::to_string(u) + ", " + std::to_string(v) + ")";
  }
};

using TimeInterval = std::pair<uintT, uintT>;
template <typename Weight>
class TemporalIntervalEdge : public TemporalEdge<Weight, TimeInterval> {};

using Timestamp = uintT;
template <typename Weight>
class TemporalTimestampEdge : public TemporalEdge<Weight, Timestamp> {};

template <typename Weight, typename TemporalInfo>
class TemporalGraph {
 public:
  using Edge = TemporalEdge<Weight, TemporalInfo>;

  uintV n;

  TemporalGraph(uintV n) : n(n) {};
  virtual uintV num_vertices() const = 0;
};

template <typename Weight>
class TemporalTimestampGraph : public TemporalGraph<Weight, Timestamp> {
 public:
  using Edge = typename TemporalGraph<Weight, Timestamp>::Edge;

  explicit TemporalTimestampGraph(uintV n)
      : TemporalGraph<Weight, Timestamp>(n) {};
  TemporalTimestampGraph(uintV n, const parlay::sequence<Edge>& edges)
      : TemporalGraph<Weight, Timestamp>(n), csr(n, edges) {}

  template <typename Predicate>
  parlay::sequence<Edge> GetEdges(uintV u, Predicate f) const {
    auto edges = csr.GetEdges(u);
    return parlay::filter(edges, f);
  }

  uintV num_vertices() const override { return this->n; }

 private:
  CSR<Edge> csr;
};

#endif  // TEMPORAL_GRAPH_H_
