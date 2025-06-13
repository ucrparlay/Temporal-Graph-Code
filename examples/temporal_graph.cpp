#include "temporal_graph.h"

#include <parlay/primitives.h>

template <typename Info>
void TemporalTimestampGraph<Info>::AddEdge(const Edge& e) {
  edges.push_back(e);
}

template <typename Info>
parlay::sequence<typename TemporalTimestampGraph<Info>::Edge>
TemporalTimestampGraph<Info>::GetEdges(
    TemporalTimestampGraph<Info>::Query query) const {
  return parlay::filter(edges, [&](Edge e) {
    return e.u == query.u && e.temporal_info >= query.t;
  });
}

template <typename Info>
int TemporalTimestampGraph<Info>::size() const {
  return this->n;
}
