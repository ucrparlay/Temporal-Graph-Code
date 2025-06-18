#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <set>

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

  TemporalGraph(uintV n) : n(n){};
  virtual uintV num_vertices() const = 0;
};

template <typename Weight>
class TemporalTimestampGraph : public TemporalGraph<Weight, Timestamp> {
 public:
  using Edge = TemporalGraph<Weight, Timestamp>::Edge;
  TemporalTimestampGraph(uintV n) : TemporalGraph<Weight, Timestamp>(n){};
  TemporalTimestampGraph(uintV n, const parlay::sequence<Edge>& edges);
  parlay::sequence<Edge> GetEdges(uintV u, Timestamp t) const;
  uintV num_vertices() const;

 private:
  parlay::sequence<uintV> vertices; /* indexes into edges for CSR */
  parlay::sequence<Edge> edges;
};

/**
 * IMPL (not sure how to fix cmake)
 */

template <typename Weight>
TemporalTimestampGraph<Weight>::TemporalTimestampGraph(
    uintV n, const parlay::sequence<Edge>& edges)
    : TemporalGraph<Weight, Timestamp>(n) {
  this->edges = edges;
  /// TODO: setup CSR
}

template <typename Weight>
parlay::sequence<typename TemporalTimestampGraph<Weight>::Edge>
TemporalTimestampGraph<Weight>::GetEdges(uintV u, Timestamp t) const {
  /// TODO: setup CSR
  return parlay::filter(
      edges, [&](Edge e) { return e.u == u && e.temporal_info >= t; });
}

template <typename Weight>
uintV TemporalTimestampGraph<Weight>::num_vertices() const {
  return this->n;
}

#endif  // TEMPORAL_GRAPH_H_
