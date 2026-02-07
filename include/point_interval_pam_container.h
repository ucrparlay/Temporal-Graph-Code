#pragma once

#include <vector>

#include "pam/pam.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "predicate.h"
#include "temporal_edge.h"

template <typename Weight>
class PointIntervalPamContainer {
 public:
  using Edge = TemporalTimestampEdge<Weight>;
  using Predicate = TemporalPredicate<Timestamp, Edge>;
  using PredicateKind = typename Predicate::Kind;

  struct InnerTreeEntry {
    using key_t = Timestamp;
    using val_t = Edge;
    static inline bool comp(key_t a, key_t b) { return a < b; }
  };
  using inner_map_t = pam_map<InnerTreeEntry>;

  struct OutterTreeEntry {
    using key_t = uintV;
    using val_t = inner_map_t;
    static inline bool comp(key_t a, key_t b) { return a < b; }
  };
  using outter_map_t = pam_map<OutterTreeEntry>;

  PointIntervalPamContainer(uintV n) : n(n), m(0) {
    parlay::sequence<std::pair<uintV, inner_map_t>> init(n);
    parlay::parallel_for(
        0, n, [&](uintV i) { init[i] = std::make_pair(i, inner_map_t()); });
    outter_map = outter_map_t::multi_insert(outter_map, init);
  }

  PointIntervalPamContainer(uintV n, const outter_map_t& outter_map, size_t m)
      : n(n), m(m), outter_map(outter_map) {}

  template <typename Seq>
  PointIntervalPamContainer BatchInsert(const Seq& edges) {
    m += edges.size();
    auto add = parlay::map(edges, [](const Edge& e) {
      return std::make_pair(e.u,
                            inner_map_t(std::make_pair(e.temporal_info, e)));
    });
    auto new_outter_map = outter_map_t::multi_insert_combine(
        outter_map, add, [](const inner_map_t& a, const inner_map_t& b) {
          return inner_map_t::map_union(a, b);
        });
    return PointIntervalPamContainer(n, new_outter_map, m);
  }

  void Init(const parlay::sequence<Edge>& edges) { *this = BatchInsert(edges); }
  void init(const parlay::sequence<Edge>& edge_set) { Init(edge_set); }

  parlay::sequence<Edge> GetEdges(uintV u) const {
    auto inner_map = outter_map.find(u).value();
    parlay::sequence<Edge> edges(inner_map.size());
    inner_map_t::foreach_index(inner_map,
                               [&](auto& et, uint i) { edges[i] = et.second; });
    return edges;
  }
  parlay::sequence<Edge> get_edges(uintV u) const { return GetEdges(u); }

  parlay::sequence<Edge> query(uintV u,
                               const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return GetEdges(u);
    auto all = GetEdges(u);
    return parlay::filter(all, [&](const Edge& e) {
      return MatchAllPredicates(predicates, e);
    });
  }

  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    return query(u, predicates).size();
  }

  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kGreaterThan, PredicateKind::kLessThan,
            PredicateKind::kEqual, PredicateKind::kGreaterThanOrEqual,
            PredicateKind::kLessThanOrEqual, PredicateKind::kBetween};
  }

  uintV num_vertices() const { return n; }

  size_t num_edges() const { return m; }

 private:
  uintV n, m;
  outter_map_t outter_map;
};
