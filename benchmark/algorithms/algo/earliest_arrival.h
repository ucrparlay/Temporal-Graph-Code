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

inline bool AtomicMin(std::atomic<int64_t>& cell,
                      int64_t candidate) {
  int64_t old = cell.load(std::memory_order_relaxed);

  while (candidate < old) {
    if (cell.compare_exchange_weak(
            old, candidate,
            std::memory_order_relaxed,
            std::memory_order_relaxed))
      return true;
  }

  return false;
}

}  
template <class GraphT>
size_t TemporalEarliestArrival(
    uintV source,
    const GraphT& G,
    int64_t start_time,
    std::vector<int64_t>* arrival_out = nullptr) {

  using Edge = typename GraphT::Edge;
  using Predicate = typename GraphT::Predicate;

  using EdgeTimestamp = std::decay_t<
      decltype(std::declval<const Edge&>()
                   .temporal_info)>;

  static_assert(
      std::is_same_v<EdgeTimestamp, Timestamp>,
      "TemporalEarliestArrival requires timestamp edges, "
      "not intervals");

  static_assert(
      std::is_integral_v<Timestamp> &&
      std::numeric_limits<Timestamp>::digits <=
          std::numeric_limits<int64_t>::digits,
      "EarliestArrival requires an integral Timestamp "
      "representable in int64_t");

  constexpr int64_t INF =
      std::numeric_limits<int64_t>::max();

  constexpr int64_t TS_MIN =
      static_cast<int64_t>(
          std::numeric_limits<Timestamp>::lowest());

  constexpr int64_t TS_MAX =
      static_cast<int64_t>(
          std::numeric_limits<Timestamp>::max());

  const size_t n =
      static_cast<size_t>(G.num_vertices());

  if (source >= n || start_time == INF) {
    if (arrival_out)
      arrival_out->assign(n, INF);

    return 0;
  }

  auto arrival =
      std::make_unique<std::atomic<int64_t>[]>(n);

  auto scheduled_round =
      std::make_unique<std::atomic<uint64_t>[]>(n);

  std::unique_ptr<int64_t[]> last_expanded(
      new int64_t[n]);

  parlay::parallel_for(0, n, [&](size_t i) {
    arrival[i].store(
        INF, std::memory_order_relaxed);

    scheduled_round[i].store(
        0, std::memory_order_relaxed);

    last_expanded[i] = INF;
  });

  arrival[source].store(
      start_time, std::memory_order_relaxed);

  hashbag<uintV> next_bag(
      std::max<size_t>(n, 1));

  auto packed =
      parlay::sequence<uintV>::uninitialized(n);

  packed[0] = source;

  size_t frontier_size = 1;
  uint64_t round_id = 0;

  while (frontier_size != 0) {
    ++round_id;

    parlay::parallel_for(
        0, frontier_size, [&](size_t fi) {

      const uintV u = packed[fi];

      const int64_t a =
          arrival[u].load(
              std::memory_order_relaxed);

      if (a == INF || a > TS_MAX)
        return;

      const int64_t cutoff =
          std::max(a, TS_MIN);

      const int64_t previous =
          last_expanded[u];

      if (cutoff >= previous)
        return;

      last_expanded[u] = cutoff;

      const std::vector<Predicate> predicates{
          previous == INF
              ? Predicate::GreaterThanOrEqual(
                    static_cast<Timestamp>(cutoff))
              : Predicate::Between(
                    static_cast<Timestamp>(cutoff),
                    static_cast<Timestamp>(previous - 1))
      };

      auto relax = [&](const Edge& e) {
        const uintV v = e.v;

        if (v >= n)
          return;

        const int64_t edge_time =
            static_cast<int64_t>(e.temporal_info);

        if (edge_time >= INF - 1)
          return;

        const int64_t candidate =
            edge_time + 1;

        if (temporal_ea_detail::AtomicMin(
                arrival[v], candidate)) {

          if (scheduled_round[v].exchange(
                  round_id,
                  std::memory_order_relaxed)
              != round_id) {

            next_bag.insert(v);
          }
        }
      };

      G.for_each_edge_parallel(
          u, predicates, relax);
    });

    frontier_size =
        next_bag.pack_into(
            parlay::make_slice(packed));
  }

  if (arrival_out) {
    arrival_out->resize(n);

    parlay::parallel_for(0, n, [&](size_t i) {
      (*arrival_out)[i] =
          arrival[i].load(
              std::memory_order_relaxed);
    });
  }

  return parlay::reduce(
      parlay::delayed_seq<size_t>(
          n, [&](size_t i) {
            return size_t(
                arrival[i].load(
                    std::memory_order_relaxed) != INF);
          }));
}