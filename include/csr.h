#ifndef CSR_H_

#define CSR_H_



#include <algorithm>
#include <cstddef>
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

  size_t out_degree(uintV u) const {
      return static_cast<size_t>(offset[u + 1] - offset[u]);
  }
  // Auxiliary index size in bytes (excluding raw edge storage).
  size_t index_size_bytes() const {
      return offset.size() * sizeof(uintV);
  }


  // Zero-copy raw CSR traversal for TemporalEdgeMapSparse.
 template <class Visitor>
 inline void parallel_for_each_raw_edge_indexed(
     uintV u, size_t grain_size, Visitor&& vis) const {
   const size_t first = offset[u];
   const size_t degree = offset[u + 1] - first;
   if (degree > grain_size) {
     parlay::parallel_for(0, degree, [&](size_t j) {
       vis(j, edges[first + j]);
     }, grain_size);
   } else {
     for (size_t j = 0; j < degree; ++j) {
       vis(j, edges[first + j]);
     }
   }
 }

 // Timestamp-only zero-copy filtered traversal for dense edgeMap.
 // Deliberately disabled for interval CSR: TemporalGraph's kCover
 // dispatch expects interval-specific for_each_cover_parallel().
 template <class Visitor, class TI = TemporalType,
           std::enable_if_t<std::is_same_v<TI, Timestamp>, int> = 0>
 inline void for_each(
     uintV u, const std::vector<Predicate>& predicates,
     Visitor&& vis) const {
   const size_t first_index = offset[u];
   const size_t last_index = offset[u + 1];

   if (predicates.size() == 1 &&
       predicates[0].kind() == PredicateKind::kBetween) {
     const Timestamp lo_ts = predicates[0].lhs();
     const Timestamp hi_ts = predicates[0].rhs();
     auto first = edges.begin() + first_index;
     auto last = edges.begin() + last_index;
     auto lo = std::lower_bound(first, last, lo_ts,
         [](const Edge& e, const Timestamp& t) {
           return e.temporal_info < t;
         });
     auto hi = std::upper_bound(lo, last, hi_ts,
         [](const Timestamp& t, const Edge& e) {
           return t < e.temporal_info;
         });
     for (auto it = lo; it != hi; ++it) vis(*it);
     return;
   }

   for (size_t j = first_index; j < last_index; ++j) {
     if (predicates.empty() ||
         MatchAllPredicates(predicates, edges[j])) {
       vis(edges[j]);
     }
   }
 }

 parlay::sequence<Edge> GetEdges(uintV u) const {

    parlay::sequence<Edge> res(offset[u + 1] - offset[u]);

    parlay::copy(edges.cut(offset[u], offset[u + 1]), res);

    return res;

  }



  parlay::sequence<Edge> GetEdges(uintV u,

                                  std::function<bool(const Edge&)> f) const {

    auto all_edges = GetEdges(u);

    return parlay::filter(all_edges, f);

  }

  parlay::sequence<Edge> get_edges(uintV u) const { return GetEdges(u); }



/*  parlay::sequence<Edge> query(uintV u,

                               const std::vector<Predicate>& predicates) const {

    if (predicates.empty()) return GetEdges(u);

    if constexpr (std::is_same_v<TemporalType, Timestamp>) {

      size_t lo = offset[u], hi = offset[u + 1];

      std::vector<const Predicate*> remaining;

      // First index in [l, r) with edges[i].temporal_info >= t.

      auto lb = [&](size_t l, size_t r, Timestamp t) {

        while (l < r) {

          size_t m = l + (r - l) / 2;

          if (edges[m].temporal_info < t) l = m + 1; else r = m;

        }

        return l;

      };

      // First index in [l, r) with edges[i].temporal_info > t.

      auto ub = [&](size_t l, size_t r, Timestamp t) {

        while (l < r) {

          size_t m = l + (r - l) / 2;

          if (!(t < edges[m].temporal_info)) l = m + 1; else r = m;

        }

        return l;

      };

      for (const auto& p : predicates) {

        switch (p.kind()) {

          case PredicateKind::kGreaterThan:

            lo = ub(lo, hi, p.lhs()); break;

          case PredicateKind::kGreaterThanOrEqual:

            lo = lb(lo, hi, p.lhs()); break;

          case PredicateKind::kLessThan:

            hi = lb(lo, hi, p.lhs()); break;

          case PredicateKind::kLessThanOrEqual:

            hi = ub(lo, hi, p.lhs()); break;

          case PredicateKind::kEqual: {

            size_t nlo = lb(lo, hi, p.lhs());

            hi = ub(nlo, hi, p.lhs());

            lo = nlo;

            break;

          }

          case PredicateKind::kBetween: {

            lo = lb(lo, hi, p.lhs());

            hi = ub(lo, hi, p.rhs());

            break;

          }

          case PredicateKind::kCustom:

            remaining.push_back(&p);

            break;

        }

        if (lo >= hi) return {};

      }

      auto slice = edges.cut(lo, hi);

      if (remaining.empty()) {

        parlay::sequence<Edge> res(hi - lo);

        parlay::copy(slice, res);

        return res;

      }

      return parlay::filter(slice, [&](const Edge& e) {

        for (const auto* p : remaining)

          if (!p->Evaluate(e)) return false;

        return true;

      });

    } else {

      auto all_edges = GetEdges(u);

      return parlay::filter(all_edges, [&](const Edge& e) {

        return MatchAllPredicates(predicates, e);

      });

    }

  }

    */
  template <class Visitor>
inline void for_each_parallel(
    uintV u,
    const std::vector<Predicate>& predicates,
    Visitor&& vis) const {

  constexpr size_t kGrain = 1000;
  constexpr size_t kParallelThreshold = 2048;

  const size_t first_index = offset[u];
  const size_t last_index = offset[u + 1];

  // Timestamp: binary search + parallel traversal.
  if constexpr (std::is_same_v<TemporalType, Timestamp>) {
    if (predicates.size() == 1 &&
        predicates[0].kind() == PredicateKind::kBetween) {

      const Timestamp lo_ts = predicates[0].lhs();
      const Timestamp hi_ts = predicates[0].rhs();

      auto first = edges.begin() + first_index;
      auto last = edges.begin() + last_index;

      auto lo = std::lower_bound(
          first, last, lo_ts,
          [](const Edge& e, const Timestamp& t) {
            return e.temporal_info < t;
          });

      auto hi = std::upper_bound(
          lo, last, hi_ts,
          [](const Timestamp& t, const Edge& e) {
            return t < e.temporal_info;
          });

      const size_t begin =
          static_cast<size_t>(lo - edges.begin());
      const size_t count =
          static_cast<size_t>(hi - lo);

      if (count >= kParallelThreshold) {
        parlay::parallel_for(
            0, count,
            [&](size_t j) {
              vis(edges[begin + j]);
            },
            kGrain);
      } else {
        for (size_t j = 0; j < count; ++j) {
          vis(edges[begin + j]);
        }
      }
      return;
    }
  }

  // General predicate fallback.
  // Also supports CSR<Weight, TimeInterval>.
  const size_t degree = last_index - first_index;

  auto process_edge = [&](size_t j) {
    const Edge& e = edges[first_index + j];

    if (predicates.empty() ||
        MatchAllPredicates(predicates, e)) {
      vis(e);
    }
  };

  if (degree >= kParallelThreshold) {
    parlay::parallel_for(
        0, degree, process_edge, kGrain);
  } else {
    for (size_t j = 0; j < degree; ++j) {
      process_edge(j);
    }
  }
}


    parlay::sequence<Edge> query(uintV u,

                               const std::vector<Predicate>& predicates) const {

    if (predicates.empty()) return GetEdges(u);



    if constexpr (std::is_same_v<TemporalType, Timestamp>) {

      if (predicates.size() == 1 &&

          predicates[0].kind() == PredicateKind::kBetween) {

        const Timestamp l = predicates[0].lhs();

        const Timestamp r = predicates[0].rhs();



        const size_t begin = offset[u];

        const size_t end = offset[u + 1];



        auto first = edges.begin() + begin;

        auto last = edges.begin() + end;



        auto lo = std::lower_bound(

            first, last, l,

            [](const Edge& e, const Timestamp& t) {

              return e.temporal_info < t;

            });



        auto hi = std::upper_bound(

            lo, last, r,

            [](const Timestamp& t, const Edge& e) {

              return t < e.temporal_info;

            });



        return parlay::tabulate(static_cast<size_t>(hi - lo),

                                [lo](size_t i) { return lo[i]; });

      }

    }



    auto all_edges = GetEdges(u);

    return parlay::filter(all_edges, [&](const Edge& e) {

      return MatchAllPredicates(predicates, e);

    });

  }



  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {

    if constexpr (std::is_same_v<TemporalType, Timestamp>) {

      if (predicates.size() == 1 &&

          predicates[0].kind() == PredicateKind::kBetween) {

        const Timestamp l = predicates[0].lhs();

        const Timestamp r = predicates[0].rhs();



        auto first = edges.begin() + offset[u];

        auto last = edges.begin() + offset[u + 1];



        auto lo = std::lower_bound(

            first, last, l,

            [](const Edge& e, const Timestamp& t) {

              return e.temporal_info < t;

            });



        auto hi = std::upper_bound(

            lo, last, r,

            [](const Timestamp& t, const Edge& e) {

              return t < e.temporal_info;

            });
        return static_cast<size_t>(hi - lo);
      }
    }
    return query(u, predicates).size();

  }



  std::vector<PredicateKind> supported_predicates() const {

    if constexpr (std::is_same_v<TemporalType, Timestamp>) {

      return {PredicateKind::kGreaterThan, PredicateKind::kLessThan,

              PredicateKind::kEqual, PredicateKind::kGreaterThanOrEqual,

              PredicateKind::kLessThanOrEqual, PredicateKind::kBetween};

    } else if constexpr (std::is_same_v<TemporalType, TimeInterval>) {

      return {PredicateKind::kLGreaterThan, PredicateKind::kLLessThan,

              PredicateKind::kRGreaterThan, PredicateKind::kRLessThan,

              PredicateKind::kCover};

    } else {

      return {};

    }

  }



  void ReadFromPbbsFile(const std::string& filename) {

    const auto chars = parlay::chars_from_file(filename);

    ReadFromPbbs(chars);

  }



  /**

   * Parses a char sequence (parlay::chars). Use ReadFromPbbsFile with filename.

   * This only sets u,v values of an edge.

   * TemporalInfo is left uninitialized.

   *

   * Separated out for testing purposes.

   *

   * @param chars input

   *

   * Based on

   * https\://github.com/ucrparlay/PASGAL/blob/d6019ea01edd50e8f88acf0c13ba19566f7e36e7/src/graph.h#L112-L161

   */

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

    parlay::parallel_for(0, N, [&](size_t i) {

      offset[i] = parlay::internal::chars_to_int_t<uintV>(

          make_slice(tokens_seq[i + 3]));

    });

    offset[N] = M;

    parlay::parallel_for(0, M, [&](size_t i) {

      edges[i].v = parlay::internal::chars_to_int_t<uintV>(

          make_slice(tokens_seq[i + N + 3]));

    });

    parlay::parallel_for(0, N, [&](size_t i) {

      parlay::parallel_for(offset[i], offset[i + 1],

                           [&](size_t j) { edges[j].u = i; });

    });

    if (weighted_input) {

      parlay::parallel_for(0, M, [&](size_t i) {

        if constexpr (std::is_integral_v<WeightType>) {

          edges[i].w = parlay::internal::chars_to_int_t<uintV>(

              make_slice(tokens_seq[i + N + M + 3]));

        } else if constexpr (std::is_floating_point_v<WeightType>) {

          edges[i].w = parlay::chars_to_double(tokens_seq[i + N + M + 3]);

        } else {

          std::cerr << "Error: WeightType is not arithmetic" << std::endl;

          abort();

        }

      });

    }

  }



  uintV n;  // TODO: move to private: with _ suffix for private member vars



 private:

  parlay::sequence<uintV> offset;

  parlay::sequence<Edge> edges;



  void BuildCSR() {

    offset.resize(n + 1);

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
