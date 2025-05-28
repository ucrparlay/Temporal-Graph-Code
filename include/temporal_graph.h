#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include <set>

#include "temporal_edge.h"

template <typename EdgeInfo, typename EdgeTemporalInfo>
class TemporalGraph {
  typedef TemporalEdge<EdgeInfo, EdgeTemporalInfo> Edge;
  typedef std::pair<int, Timestamp> Query;
  virtual parlay::sequence<Edge> GetEdges(Query u) = 0;
  virtual parlay::sequence<Edge> GetEdges(parlay::sequence<Query> u) = 0;
};

template <typename Info>
class TemporalTimestampGraph : public TemporalGraph<Info, Timestamp> {
  typedef TemporalEdge<Info, Timestamp> Edge;
  typedef std::pair<int, Timestamp> Query;
  parlay::sequence<Edge> GetEdges(Query u);
  parlay::sequence<Edge> GetEdges(parlay::sequence<Query> u);
};

#endif  // TEMPORAL_GRAPH_H_
