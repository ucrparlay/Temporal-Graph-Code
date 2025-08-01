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

  bool operator==(const TemporalEdge& other) const {
    return u == other.u && v == other.v && w == other.w &&
           temporal_info == other.temporal_info;
  }

  operator std::string() const {
    return "TemporalTimestampEdge(" + std::to_string(this->u) + ", " +
           std::to_string(this->v) + ", " + std::to_string(this->w) + ", " +
           std::to_string(this->temporal_info) + ")";
  }
};

using TimeInterval = std::pair<uintT, uintT>;
template <typename Weight>
using TemporalIntervalEdge = TemporalEdge<Weight, TimeInterval>;

using Timestamp = uintT;
template <typename Weight>
using TemporalTimestampEdge = TemporalEdge<Weight, Timestamp>;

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

  parlay::sequence<Edge> GetEdges(uintV u) const { return csr.GetEdges(u); }

  // TODO: remove (just filter out what you want)
  template <typename Predicate>
  parlay::sequence<Edge> GetEdges(uintV u, Predicate f) const {
    auto edges = csr.GetEdges(u);
    return parlay::filter(edges, f);
  }

  uintV num_vertices() const override { return this->n; }

 private:
  CSR<Edge> csr;
};

template <typename W>
parlay::sequence<TemporalTimestampEdge<W>> RandomTemporalTimestampEdges(
    size_t n, size_t m, int seed = 0) {
  constexpr int mul = 1e9 + 7;
  constexpr int MAX_WEIGHT = 1 << 10;
  constexpr int MAX_TIME = 1 << 16;
  auto edgelist = parlay::sequence<TemporalTimestampEdge<W>>::uninitialized(m);
  parlay::parallel_for(0, m, [&](size_t i) {
    uintV u = parlay::hash32(seed * mul + i * 4) % n;
    uintV v = parlay::hash32(seed * mul + i * 4 + 1) % n;
    uintV w = parlay::hash32(seed * mul + i * 4 + 2) % MAX_WEIGHT;
    uintV t = parlay::hash32(seed * mul + i * 4 + 3) % MAX_TIME;
    edgelist[i] = {u, v, w, t};
  });
  return edgelist;
}

#endif  // TEMPORAL_GRAPH_H_
