#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algorithms/algo/earliest_arrival.h"
#include "algorithms/test/test_bfs.h"  // PickSources, RunBfsAcrossSources, ReportTopKBfs.
#include "baselines/kairos/load_source.h"  // Include only here; header lacks guard.

template <class Graph>
std::vector<uintV> SelectEarliestArrivalSources(const Graph& G) {
  return FLAGS_sources_file.empty()
      ? PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed)
      : LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
}

// Fixed departure time, one run for each source (with BFS warmups/rounds).
template <class Graph>
void RunTimestampTemporalEarliestArrivalBenchmark(
    const Graph& G, const std::vector<uintV>& sources, int64_t start_time) {
  std::cout << "[temporal_ea] graph_type=timestamp"
            << " num_sources=" << sources.size()
            << " source_seed=" << FLAGS_source_seed
            << " sources_file=" << FLAGS_sources_file
            << " top_sources=" << FLAGS_top_sources
            << " start_time=" << start_time
            << " end_time=unbounded"
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds
            << " mode=parallel_label_correcting"
            << " traversal_time=1\n";

  auto results = RunBfsAcrossSources("[temporal_ea]", sources, [&](uintV src) -> size_t {
    return TemporalEarliestArrival(src, G, start_time);
  });
  ReportTopKBfs("[temporal_ea]", results, FLAGS_top_sources);
}

// Independent serial temporal label-setting reference. Uses raw get_edges(),
// not the optimized GreaterThanOrEqual path, to catch predicate bugs.
template <class Graph>
std::vector<int64_t> EarliestArrivalReference(const Graph& G, uintV source,
                                              int64_t start_time) {
  constexpr int64_t INF = std::numeric_limits<int64_t>::max();
  const size_t n = static_cast<size_t>(G.num_vertices());
  std::vector<int64_t> arrival(n, INF);
  if (source >= n) return arrival;

  using Item = std::pair<int64_t, uintV>;
  std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
  arrival[source] = start_time;
  pq.emplace(start_time, source);

  while (!pq.empty()) {
    const auto [a, u] = pq.top();
    pq.pop();
    if (a != arrival[u]) continue;
    for (const auto& e : G.get_edges(u)) {
      if (e.v >= n) continue;
      const int64_t t = static_cast<int64_t>(e.temporal_info);
      const int64_t candidate = t + 1;
      if (t >= a && candidate < arrival[e.v]) {
          arrival[e.v] = candidate;
          pq.emplace(candidate, e.v);
      }
    }
  }
  return arrival;
}

template <class Graph>
void CheckEarliestArrivalAgainstReference(
    const Graph& G, const std::vector<uintV>& sources, int64_t start_time) {
  constexpr int64_t INF = std::numeric_limits<int64_t>::max();
  for (uintV src : sources) {
    std::vector<int64_t> actual;
    const size_t count = TemporalEarliestArrival(src, G, start_time, &actual);
    const auto expected = EarliestArrivalReference(G, src, start_time);
    if (actual != expected) {
      size_t bad = 0;
      while (bad < expected.size() && actual[bad] == expected[bad]) ++bad;
      throw std::runtime_error("EarliestArrival mismatch source=" + std::to_string(src) +
                               " start=" + std::to_string(start_time) +
                               " vertex=" + std::to_string(bad) +
                               " actual=" + std::to_string(actual[bad]) +
                               " expected=" + std::to_string(expected[bad]));
    }
    const size_t expected_count = static_cast<size_t>(std::count_if(
        expected.begin(), expected.end(), [&](int64_t a) { return a != INF; }));
    if (count != expected_count) {
      throw std::runtime_error("EarliestArrival reached count mismatch");
    }
  }
}
