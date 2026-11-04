#pragma once


#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "algorithms/algo/pc.h"
#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"

namespace pc {

// All static and temporal modes use this exact neighbor-iterator contract:
//   scan(u, callback) ; callback(v) returns false to request early stopping.
// Static CSR can genuinely stop its adjacency scan; temporal for_each_edge
// usually cannot break, but skips additional callback work after a match.

template <class Graph, class Predicate>
BatchReport TemporalRun(const Graph& G,
                        const std::vector<Predicate>& preds,
                        const std::vector<Pair>& pairs,
                        Options opt) {
  auto scan = [&](uintV u, auto&& emit) {
    bool continue_scan = true;
    G.for_each_edge(u, preds, [&](const auto& e) {
      if (continue_scan) continue_scan = emit(e.v);
    });
  };
  return Benchmark(G.num_vertices(), pairs, scan, opt);
}

template <class StaticCSR>
BatchReport StaticRun(const StaticCSR& SG,
                      const std::vector<Pair>& pairs,
                      Options opt) {
  auto scan = [&](uintV u, auto&& emit) {
    const size_t degree = SG.degree(u);
    const uintV* neighbors = SG.neighbors(u);
    for (size_t i = 0; i < degree; ++i)
      if (!emit(neighbors[i])) break;
  };
  return Benchmark(SG.num_vertices(), pairs, scan, opt);
}

// Use these to combine the 20 per-predicate answer arrays in exactly the
// AM-tree order: predicate 0's 100 pairs, then predicate 1's 100 pairs, etc.
inline void AppendAnswers(std::vector<uint8_t>& all,
                          const BatchReport& result) {
  all.insert(all.end(), result.answers.begin(), result.answers.end());
}

inline void PrintAggregate(const char* model, const char* kind,
                           const std::vector<uint8_t>& all,
                           double query_median_total_s,
                           double extract_total_s = -1) {
  uint64_t connected = 0;
  for (uint8_t a : all) connected += (a != 0);
  std::cout << std::fixed << std::setprecision(9)
            << "[pc_total] graph_type=" << model
            << " mode=" << kind
            << " num_queries=" << all.size()
            << " query_median_sum_s=" << query_median_total_s
            << " connected_count=" << connected
            << " checksum=" << Checksum(all);
  if (extract_total_s >= 0)
    std::cout << " extract_total_s=" << extract_total_s;
  std::cout << '\n';
}

}  // namespace pc

// TIMESTAMP: Between(l,r) (inclusive), same as AM-tree timestamp model.
template <class Graph>
pc::BatchReport RunTimestampStaticPCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end,
    const std::vector<pc::Pair>& pairs, pc::Options options = {}) {
  pc::Check(ts_start <= ts_end, "Invalid timestamp window");
  const auto preds = MakeWindowPredicates(ts_start, ts_end);
  auto [extracted, extract_s] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(extracted);
  pc::Check(SG.num_vertices() == G.num_vertices(),
            "Static extracted graph vertex count mismatch");
  auto report = pc::StaticRun(SG, pairs, options);
  report.extract_s = extract_s;
  pc::PrintReport("timestamp", "static", ts_start, ts_end,
                  report, extract_s);
  return report;
}

template <class Graph>
pc::BatchReport RunTimestampTemporalPCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end,
    const std::vector<pc::Pair>& pairs, pc::Options options = {}) {
  pc::Check(ts_start <= ts_end, "Invalid timestamp window");
  const auto preds = MakeWindowPredicates(ts_start, ts_end);
  auto report = pc::TemporalRun(G, preds, pairs, options);
  pc::PrintReport("timestamp", "temporal", ts_start, ts_end, report);
  return report;
}

// INTERVAL: Cover(t), i.e. start <= t <= end, matching AM-tree interval.
template <class Graph>
pc::BatchReport RunIntervalStaticPCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end,
    const std::vector<pc::Pair>& pairs, pc::Options options = {}) {
  pc::Check(ts_start == ts_end,
            "Interval PC must use Cover(t): ts_start must equal ts_end");
  const auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto [extracted, extract_s] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(extracted);
  pc::Check(SG.num_vertices() == G.num_vertices(),
            "Static extracted graph vertex count mismatch");
  auto report = pc::StaticRun(SG, pairs, options);
  report.extract_s = extract_s;
  pc::PrintReport("interval", "static", ts_start, ts_end,
                  report, extract_s);
  return report;
}

template <class Graph>
pc::BatchReport RunIntervalTemporalPCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end,
    const std::vector<pc::Pair>& pairs, pc::Options options = {}) {
  pc::Check(ts_start == ts_end,
            "Interval PC must use Cover(t): ts_start must equal ts_end");
  const auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto report = pc::TemporalRun(G, preds, pairs, options);
  pc::PrintReport("interval", "temporal", ts_start, ts_end, report);
  return report;
}
