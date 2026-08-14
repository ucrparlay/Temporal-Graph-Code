#ifndef TEMPORAL_FILTER_H_
#define TEMPORAL_FILTER_H_

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include "types.h"

template <class GraphT, class PredT>
void TemporalFilterAllEdges(
    const GraphT& G,
    const std::vector<PredT>& predicates,
    parlay::sequence<size_t>& per_vertex_counts) {

  const size_t n = static_cast<size_t>(G.num_vertices());

  if (per_vertex_counts.size() != n) {
    throw std::runtime_error(
        "TemporalFilterAllEdges: per_vertex_counts has wrong size");
  }

  parlay::parallel_for(0, n, [&](size_t uu) {
    const uintV u = static_cast<uintV>(uu);

    size_t local_count = 0;

    G.for_each_edge(
        u,
        predicates,
        [&](const auto& /* edge */) {
          ++local_count;
        });

    per_vertex_counts[uu] = local_count;
  });
}

inline uint64_t SumTemporalFilteredEdges(
    const parlay::sequence<size_t>& per_vertex_counts) {

  uint64_t total = 0;

  for (size_t c : per_vertex_counts) {
    total += static_cast<uint64_t>(c);
  }

  return total;
}

#endif  // TEMPORAL_FILTER_H_