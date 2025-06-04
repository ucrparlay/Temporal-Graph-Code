#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include <set>

#include "temporal_edge.h"

template <typename EdgeInfo, typename EdgeTemporalInfo>
class TemporalGraph {
 public:
  TemporalGraph(int n) : n(n){};
  class Edge : public TemporalEdge<EdgeInfo, EdgeTemporalInfo> {};
  virtual int size() const = 0;

 protected:
  int n;
};

template <typename Info>
class TemporalTimestampGraph : public TemporalGraph<Info, Timestamp> {
 public:
  typedef typename TemporalGraph<Info, Timestamp>::Edge Edge;
  TemporalTimestampGraph(int n) : TemporalGraph<Info, Timestamp>(n){};
  TemporalTimestampGraph(int n, const parlay::sequence<Edge>& edges);
  parlay::sequence<Edge> GetEdges(vertexType u, Timestamp t) const;
  int size() const override;

 private:
  parlay::sequence<vertexType> vertices; /* indexes into edges for CSR */
  parlay::sequence<Edge> edges;
};

/**
 * IMPL (not sure how to fix cmake)
 */

#include <parlay/primitives.h>

template <typename Info>
TemporalTimestampGraph<Info>::TemporalTimestampGraph(
    vertexType n, const parlay::sequence<Edge>& edges)
    : TemporalGraph<Info, Timestamp>(n) {
  this->edges = edges;
  /// TODO: setup CSR
}

template <typename Info>
parlay::sequence<typename TemporalTimestampGraph<Info>::Edge>
TemporalTimestampGraph<Info>::GetEdges(vertexType u, Timestamp t) const {
  /// TODO: setup CSR
  return parlay::filter(
      edges, [&](Edge e) { return e.u == u && e.temporal_info >= t; });
}

template <typename Info>
int TemporalTimestampGraph<Info>::size() const {
  return this->n;
}

#endif  // TEMPORAL_GRAPH_H_
