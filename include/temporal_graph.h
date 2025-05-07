#ifndef TEMPORAL_GRAPH_H_
#define TEMPORAL_GRAPH_H_

#include <set>

#include "temporal_edge.h"

template <typename EdgeType>
class TemporalGraph {
  virtual std::set<EdgeType> GetNeighbors(int u, int f) const = 0;
};

template <typename Info>
class TemporalIntervalGraph : TemporalGraph<TemporalIntervalEdge<Info>> {};

template <typename Info>
class TemporalTimestampGraph : TemporalGraph<TemporalTimestampEdge<Info>> {};

#endif  // TEMPORAL_GRAPH_H_
