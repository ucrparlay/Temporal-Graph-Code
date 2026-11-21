#ifndef CSR_H_
#define CSR_H_
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include "debug.h"
#include "parlay/io.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "predicate.h"
#include "temporal_edge.h"
#include "types.h"
template <typename WeightType, typename TemporalType>
class CSR {
 public:
  using Edge = TemporalEdge<WeightType, TemporalType>;
  using Predicate = TemporalPredicate<TemporalType, Edge>;
  using PredicateKind = typename Predicate::Kind;
  CSR(uintV n_) : n(n_) {}
  void Init(const parlay::sequence<Edge>& edges) {
    this->edges = edges;
    BuildCSR();
  }
  void init(const parlay::sequence<Edge>& edge_set) { Init(edge_set); }
  uintV num_vertices() const { return n; }
  size_t num_edges() const { return edges.size(); }
  size_t out_degree(uintV u) const { return static_cast<size_t>(offset[u + 1] - offset[u]); }

  size_t index_size_bytes() const { return offset.size() * sizeof(uintV); }

  template <class Visitor>
  inline void parallel_for_each_raw_edge_indexed(uintV u, size_t grain_size, Visitor&& vis) const {
    const size_t first = offset[u];
    const size_t degree = offset[u + 1] - first;
    if (degree > grain_size) {
      parlay::parallel_for(0, degree, [&](size_t j) { vis(j, edges[first + j]); }, grain_size);
    } else {
      for (size_t j = 0; j < degree; ++j) { vis(j, edges[first + j]); }
    }
  }

  template <class Visitor, class TI = TemporalType, std::enable_if_t<std::is_same_v<TI, Timestamp>, int> = 0>
  inline void for_each(uintV u, const std::vector<Predicate>& predicates, Visitor&& vis) const {
    visit_impl<false>(u, predicates, std::forward<Visitor>(vis));
  }
  parlay::sequence<Edge> GetEdges(uintV u) const {
    parlay::sequence<Edge> res(offset[u + 1] - offset[u]);
    parlay::copy(edges.cut(offset[u], offset[u + 1]), res);
    return res;
  }
  parlay::sequence<Edge> GetEdges(uintV u, std::function<bool(const Edge&)> f) const {
    auto all_edges = GetEdges(u);
    return parlay::filter(all_edges, f);
  }
  parlay::sequence<Edge> get_edges(uintV u) const { return GetEdges(u); }
  template <class Visitor>
  inline void for_each_parallel(uintV u, const std::vector<Predicate>& predicates, Visitor&& vis) const {
    visit_impl<true>(u, predicates, std::forward<Visitor>(vis));
  }
  parlay::sequence<Edge> query(uintV u, const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return GetEdges(u);
    const auto r = select_range(u, predicates);
    if (!r.need_filter) {
      return parlay::tabulate(r.hi - r.lo, [&](size_t i) { return edges[r.lo + i]; });
    }
    return parlay::filter(edges.cut(r.lo, r.hi),
                          [&](const Edge& e) { return MatchAllPredicates(predicates, e); });
  }
  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    const auto r = select_range(u, predicates);
    return r.need_filter ? query(u, predicates).size() : r.hi - r.lo;
  }
  std::vector<PredicateKind> supported_predicates() const {
    if constexpr (std::is_same_v<TemporalType, Timestamp>) {
      return {PredicateKind::kGreaterThan,        PredicateKind::kLessThan,        PredicateKind::kEqual,
              PredicateKind::kGreaterThanOrEqual, PredicateKind::kLessThanOrEqual, PredicateKind::kBetween};
    } else if constexpr (std::is_same_v<TemporalType, TimeInterval>) {
      return {PredicateKind::kLGreaterThan, PredicateKind::kLLessThan, PredicateKind::kRGreaterThan,
              PredicateKind::kRLessThan, PredicateKind::kCover};
    } else {
      return {};
    }
  }
  void ReadFromPbbsFile(const std::string& filename) {
    const auto chars = parlay::chars_from_file(filename);
    ReadFromPbbs(chars);
  }
  void ReadFromPbbs(const parlay::chars& chars) {
    auto tokens_seq = tokens(chars);
    auto header = tokens_seq[0];
    size_t N = n = chars_to_ulong_long(tokens_seq[1]);
    size_t M = chars_to_ulong_long(tokens_seq[2]);
    bool weighted_input;
    if (header == parlay::to_chars("WeightedAdjacencyGraph")) {
      weighted_input = true;
      assert(tokens_seq.size() == N + M + M + 3);
    } else if (header == parlay::to_chars("AdjacencyGraph")) {
      weighted_input = false;
      assert(tokens_seq.size() == N + M + 3);
    } else {
      std::cerr << "Unrecognized header" << std::endl;
      abort();
    }
    offset = decltype(offset)(N + 1, 0);
    edges = decltype(edges)(M);
    parlay::parallel_for(
        0, N, [&](size_t i) { offset[i] = parlay::internal::chars_to_int_t<uintV>(make_slice(tokens_seq[i + 3])); });
    offset[N] = M;
    parlay::parallel_for(0, M, [&](size_t i) {
      edges[i].v = parlay::internal::chars_to_int_t<uintV>(make_slice(tokens_seq[i + N + 3]));
    });
    parlay::parallel_for(
        0, N, [&](size_t i) { parlay::parallel_for(offset[i], offset[i + 1], [&](size_t j) { edges[j].u = i; }); });
    if (weighted_input) {
      parlay::parallel_for(0, M, [&](size_t i) {
        if constexpr (std::is_integral_v<WeightType>) {
          edges[i].w = parlay::internal::chars_to_int_t<uintV>(make_slice(tokens_seq[i + N + M + 3]));
        } else if constexpr (std::is_floating_point_v<WeightType>) {
          edges[i].w = parlay::chars_to_double(tokens_seq[i + N + M + 3]);
        } else {
          std::cerr << "Error: WeightType is not arithmetic" << std::endl;
          abort();
        }
      });
    }
  }
  uintV n;  
 private:
  parlay::sequence<uintV> offset;
  parlay::sequence<Edge> edges;
  struct EdgeRange {
    size_t lo, hi;
    bool need_filter;
  };
  inline EdgeRange select_range(uintV u, const std::vector<Predicate>& predicates) const {
    size_t lo = offset[u], hi = offset[u + 1];
    if (predicates.empty()) return {lo, hi, false};
    if constexpr (!std::is_same_v<TemporalType, Timestamp>) {
      return {lo, hi, true}; 
    } else {
      const auto first = edges.begin();
      auto lb = [&](size_t l, size_t r, Timestamp t) {
        return static_cast<size_t>(
            std::lower_bound(first + l, first + r, t,
                             [](const Edge& e, const Timestamp& ts) { return e.temporal_info < ts; }) - first);
      };
      auto ub = [&](size_t l, size_t r, Timestamp t) {
        return static_cast<size_t>(
            std::upper_bound(first + l, first + r, t,
                             [](const Timestamp& ts, const Edge& e) { return ts < e.temporal_info; }) - first);
      };
      if (predicates.size() == 1) {
        const auto& p = predicates[0];
        if (p.kind() == PredicateKind::kBetween) {
          lo = lb(lo, hi, p.lhs());
          hi = ub(lo, hi, p.rhs());
          return {lo, hi, false};
        }
        if (p.kind() == PredicateKind::kGreaterThan) return {ub(lo, hi, p.lhs()), hi, false};
        if (p.kind() == PredicateKind::kGreaterThanOrEqual) return {lb(lo, hi, p.lhs()), hi, false};
      }
      bool need_filter = false;
      for (const auto& p : predicates) {
        switch (p.kind()) {
          case PredicateKind::kGreaterThan: lo = ub(lo, hi, p.lhs()); break;
          case PredicateKind::kGreaterThanOrEqual: lo = lb(lo, hi, p.lhs()); break;
          case PredicateKind::kLessThan: hi = lb(lo, hi, p.lhs()); break;
          case PredicateKind::kLessThanOrEqual: hi = ub(lo, hi, p.lhs()); break;
          case PredicateKind::kEqual: {
            lo = lb(lo, hi, p.lhs());
            hi = ub(lo, hi, p.lhs());
            break;
          }
          case PredicateKind::kBetween:
            lo = lb(lo, hi, p.lhs());
            hi = ub(lo, hi, p.rhs());
            break;
          default: need_filter = true; break; 
        }
        if (lo >= hi) return {lo, lo, false};
      }
      return {lo, hi, need_filter};
    }
  }
  template <bool Parallel, class Visitor>
  inline void visit_impl(uintV u, const std::vector<Predicate>& predicates, Visitor&& vis) const {
    constexpr size_t kGrain = 1000;
    constexpr size_t kParallelThreshold = 2048;
    const auto r = select_range(u, predicates);
    const size_t count = r.hi - r.lo;
    auto run = [&](auto&& process) {
      if constexpr (Parallel) {
        if (count >= kParallelThreshold) {
          parlay::parallel_for(0, count, process, kGrain);
          return;
        }
      }
      for (size_t j = 0; j < count; ++j) process(j);
    };
    if (!r.need_filter) {
      if constexpr (!Parallel) {
        for (auto it = edges.begin() + r.lo, last = edges.begin() + r.hi; it != last; ++it) vis(*it);
      } else {
        run([&](size_t j) { vis(edges[r.lo + j]); });
      }
    } else {
      run([&](size_t j) {
        const Edge& e = edges[r.lo + j];
        if (MatchAllPredicates(predicates, e)) vis(e);
      });
    }
  }
  void BuildCSR() {
    offset.resize(n + 1);
    if (edges.empty()) {
      parlay::parallel_for(0, static_cast<size_t>(n) + 1, [&](size_t i) { offset[i] = 0; });
      return;
    }
    parlay::sort_inplace(edges, [](const Edge& a, const Edge& b) {
      return a.u < b.u || (a.u == b.u && a.temporal_info < b.temporal_info);
    });
    parlay::parallel_for(0, edges.size() + 1, [&](size_t i) {
      size_t l = 0, r = 0;
      if (i == edges.size()) {
        l = edges[i - 1].u + 1;
        r = n + 1;
      } else if (i == 0) {
        l = 0;
        r = edges[i].u + 1;
      } else if (edges[i].u != edges[i - 1].u) {
        l = edges[i - 1].u + 1;
        r = edges[i].u + 1;
      } else {
        return;
      }
      parlay::parallel_for(l, r, [&](size_t j) { offset[j] = i; });
    });
  }
};
#endif  // CSR_H_
