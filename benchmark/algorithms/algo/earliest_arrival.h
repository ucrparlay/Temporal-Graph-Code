#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "hashbag.h"
#include "temporal_graph.h"
#include "types.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

namespace temporal_ea_detail {
inline bool AtomicMin(std::atomic<int64_t>& cell, int64_t candidate) {
  int64_t old = cell.load(std::memory_order_relaxed);
  while (candidate < old) {
    if (cell.compare_exchange_weak(old, candidate, std::memory_order_relaxed,
                                   std::memory_order_relaxed)) return true;
  }
  return false;
}
}  // namespace temporal_ea_detail

// Returns the number of temporally reachable vertices, including source.
// When arrival_out != nullptr, writes INT64_MAX for unreachable vertices.
// Requires immutable graph during the call; concurrent Visitor operations
// only use atomics. For speed, uses the graph's predicate-aware traversal:
// kGreaterThanOrEqual on timestamp CSR should be a lower_bound fast path.
template <class GraphT>
size_t TemporalEarliestArrival(uintV source, const GraphT& G, int64_t start_time,
                               std::vector<int64_t>* arrival_out = nullptr) {
  using Edge = typename GraphT::Edge;
  using Predicate = typename GraphT::Predicate;
  using EdgeTimestamp = std::decay_t<decltype(std::declval<const Edge&>().temporal_info)>;
  static_assert(std::is_same_v<EdgeTimestamp, Timestamp>,
                "TemporalEarliestArrival requires timestamp edges, not intervals");
  static_assert(std::is_integral_v<Timestamp> && sizeof(Timestamp) <= sizeof(int64_t),
                "EarliestArrival requires an integral Timestamp representable in int64_t");
  constexpr int64_t INF = std::numeric_limits<int64_t>::max();
  const size_t n = static_cast<size_t>(G.num_vertices());
  if (source >= n) {
    if (arrival_out) arrival_out->assign(n, INF);
    return 0;
  }

  auto arrival = std::make_unique<std::atomic<int64_t>[]>(n);
  auto scheduled_round = std::make_unique<std::atomic<uint64_t>[]>(n);
  parlay::parallel_for(0, n, [&](size_t i) {
    arrival[i].store(INF, std::memory_order_relaxed);
    scheduled_round[i].store(0, std::memory_order_relaxed);
  });
  arrival[source].store(start_time, std::memory_order_relaxed);

  // Xiaojun Dong's frontier/hashbag pattern: insert each improved vertex once
  // per round, but do NOT permanently mark vertices visited.
  hashbag<uintV> next_bag(std::max<size_t>(n, 1));
  auto packed = parlay::sequence<uintV>::uninitialized(n);
  parlay::sequence<uintV> frontier(1);
  frontier[0] = source;
  uint64_t round_id = 0;
  constexpr int64_t TS_MIN = static_cast<int64_t>(std::numeric_limits<Timestamp>::lowest());
  constexpr int64_t TS_MAX = static_cast<int64_t>(std::numeric_limits<Timestamp>::max());

  while (!frontier.empty()) {
    ++round_id;
    // The bag is empty initially and pack_into() empties it each round.
    parlay::parallel_for(0, frontier.size(), [&](size_t fi) {
      const uintV u = frontier[fi];
      const int64_t a = arrival[u].load(std::memory_order_relaxed);
      if (a == INF || a > TS_MAX) return;
      const Timestamp cutoff = static_cast<Timestamp>(std::max(a, TS_MIN));
      const std::vector<Predicate> predicates{Predicate::GreaterThanOrEqual(cutoff)};

      auto relax = [&](const Edge& e) {
        const uintV v = e.v;
        if (v >= n) return;
        const int64_t t = static_cast<int64_t>(e.temporal_info)+1;
        if (temporal_ea_detail::AtomicMin(arrival[v], t)) {
          if (scheduled_round[v].exchange(round_id, std::memory_order_relaxed) != round_id)
            next_bag.insert(v);
        }
      };

      // The CSR-backed graph can use lower_bound and choose its own
      // serial/parallel edge traversal threshold (2048 in current CSR).
      G.for_each_edge_parallel(u, predicates, relax);
    });

    const size_t count = next_bag.pack_into(parlay::make_slice(packed));
    frontier = parlay::tabulate(count, [&](size_t i) { return packed[i]; });
  }

  if (arrival_out) {
    arrival_out->resize(n);
    parlay::parallel_for(0, n, [&](size_t i) {
      (*arrival_out)[i] = arrival[i].load(std::memory_order_relaxed);
    });
  }
  return parlay::reduce(parlay::delayed_seq<size_t>(n, [&](size_t i) {
    return size_t(arrival[i].load(std::memory_order_relaxed) != INF);
  }));
}
