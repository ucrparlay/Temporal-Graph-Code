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
  class Query {
   public:
    vertexType u;
    EdgeTemporalInfo t;
  };
  virtual void AddEdge(const Edge& e) = 0;
  virtual parlay::sequence<Edge> GetEdges(Query u) const = 0;
  // virtual parlay::sequence<Edge> GetEdges(parlay::sequence<Query> u) = 0;
  virtual int size() const = 0;

 protected:
  int n;
};

template <typename Info>
class TemporalTimestampGraph : public TemporalGraph<Info, Timestamp> {
 public:
  typedef typename TemporalGraph<Info, Timestamp>::Edge Edge;
  typedef typename TemporalGraph<Info, Timestamp>::Query Query;
  TemporalTimestampGraph(int n) : TemporalGraph<Info, Timestamp>(n){};
  void AddEdge(const Edge& e);
  parlay::sequence<Edge> GetEdges(Query u) const override;
  // parlay::sequence<Edge> GetEdges(parlay::sequence<Query> u);
  int size() const override;

 private:
  parlay::sequence<Edge> edges;
};

/**
 * IMPL (not sure how to fix cmake)
 */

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


#endif  // TEMPORAL_GRAPH_H_
