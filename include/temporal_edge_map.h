#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include "temporal_graph.h"
#include "temporal_vertex_subset.h"
#include "utils/temporal_bfs_profile.h"

template <class GraphT>
class TemporalEdgeMap {
 public:
  using Edge = typename GraphT::Edge;
  using Predicate = typename GraphT::Predicate;

  explicit TemporalEdgeMap(
      const GraphT& graph,
      size_t grain_size = 1000)
      : G_(graph),
        grain_size_(grain_size) {}

  template <class F>
  TemporalVertexSubset temporalEdgeMap(
      TemporalVertexSubset& frontier,
      const std::vector<Predicate>& predicates,
      F& f,
      long sparsity_threshold = -1) const {

    const uintV n = G_.num_vertices();
    const size_t num_edges = G_.num_edges();

    if (frontier.numRows() != n) {
      throw std::runtime_error(
          "TemporalEdgeMap: frontier size does not match graph");
    }

    const size_t m = frontier.numNonzeros();

    if (m == 0) {
      return TemporalVertexSubset(n);
    }

    if (sparsity_threshold == -1) {
      if (num_edges > 20) {
        sparsity_threshold =
            static_cast<long>(num_edges / 20);
      } else {
        sparsity_threshold = 1;
      }
    }


    parlay::sequence<size_t> degrees;

    size_t out_degrees = 0;

    if (sparsity_threshold > 0) {
      auto t0 = Clock::now();
      frontier.toSparse();
      degrees = parlay::sequence<size_t>(m);

      parlay::parallel_for(
          0,
          m,
          [&](size_t i) {
            const uintV u = frontier.vtx(i);
            degrees[i] = G_.raw_out_degree(u);
          });

      out_degrees = parlay::reduce(degrees);
          auto t1= Clock::now();
      TemporalBFSProfile::degree_time += SecondsSince(t0, t1);
      if (out_degrees == 0) {
        return TemporalVertexSubset(n);
      }
    }


    const bool is_dense =
        (static_cast<size_t>(sparsity_threshold) <
         m + out_degrees);

    if (is_dense) {
      ++TemporalBFSProfile::dense_rounds;
      auto t0 = Clock::now();
      frontier.toDense();
      auto output=temporalEdgeMapDenseForward(
          frontier,
          predicates,
          f);
          auto t1= Clock::now();
        TemporalBFSProfile::dense_edge_map_time += SecondsSince(t0, t1);
      return output;
    }
    ++TemporalBFSProfile::sparse_rounds;
    auto t0 = Clock::now();
    auto output=temporalEdgeMapSparse(
        frontier,
        predicates,
        degrees,
        f);
        auto t1= Clock::now();
      TemporalBFSProfile::sparse_edge_map_time += SecondsSince(t0, t1);

    return output;
  }

 private:

  template <class F>
  TemporalVertexSubset temporalEdgeMapDenseForward(
      TemporalVertexSubset& frontier,
      const std::vector<Predicate>& predicates,
      F& f) const {
    const uintV n = G_.num_vertices();
   // auto t0 = Clock::now();
    parlay::sequence<uint8_t> next(
        static_cast<size_t>(n),
        0);
      //  auto t1= Clock::now();
    // TemporalBFSProfile::dense_init_time += SecondsSince(t0, t1);  
      //auto ts0= Clock::now();
   //   auto active_flags=parlay::delayed_tabulate(
     //     static_cast<size_t>(n),
       //   [&](size_t ii) -> uint8_t {
         //   return frontier.isIn(static_cast<uintV>(ii)) ? size_t{1} : size_t{0};
         // });
          //const size_t dummy_active=parlay::reduce(active_flags);
     // auto ts1= Clock::now();
     // TemporalBFSProfile::dense_frontier_scan_time += SecondsSince(ts0, ts1);
   //   auto t2 = Clock::now();
    parlay::parallel_for(
        0,
        static_cast<size_t>(n),
        [&](size_t ii) {
          const uintV u = static_cast<uintV>(ii);
          if (!frontier.isIn(u)) {
            return;
          }
          G_.for_each_edge_parallel(
              u,
              predicates,
              [&](const Edge& e) {
                const uintV v = e.v;
                if (!f.cond(v)) {
                  return;
                }
                if (f.updateAtomic(u, v, e)) {
                  next[v] = 1;
                }
              });
        });
  //      auto t3= Clock::now();
//      TemporalBFSProfile::dense_traversal_time += SecondsSince(t2, t3);
    return TemporalVertexSubset::FromDense(
        n,
        std::move(next));
  }


  template <class F>
  TemporalVertexSubset temporalEdgeMapSparse(
      TemporalVertexSubset& frontier,
      const std::vector<Predicate>& predicates,
      const parlay::sequence<size_t>& degrees,
      F& f) const {

    const uintV n = G_.num_vertices();
    const size_t m = frontier.numNonzeros();


    auto scan_result = parlay::scan(degrees);

    auto offsets = std::move(scan_result.first);
    const size_t out_edge_count = scan_result.second;

  constexpr uintV INVALID =
    std::numeric_limits<uintV>::max();

auto out_edges =
    parlay::sequence<uintV>::uninitialized(out_edge_count);

parlay::parallel_for(
    0,
    m,
    [&](size_t i) {
      const uintV u = frontier.vtx(i);
      const size_t offset = offsets[i];

      G_.parallel_for_each_raw_edge_indexed(
          u,
          grain_size_,
          [&](size_t j, const Edge& e) {

            uintV result = INVALID;
            const uintV v = e.v;

            // Match Kairos order:
            // cond -> temporal predicate -> CAS.
            if (f.cond(v) &&
                G_.edge_matches(e, predicates) &&
                f.updateAtomic(u, v, e)) {
              result = v;
            }

            // Exactly one write for every raw edge.
            out_edges[offset + j] = result;
          });
    });

auto next = parlay::filter(
    out_edges,
    [&](uintV v) {
      return v != INVALID;
    });

    return TemporalVertexSubset(
        n,
        std::move(next));
  }

 private:
  const GraphT& G_;
  size_t grain_size_;
};