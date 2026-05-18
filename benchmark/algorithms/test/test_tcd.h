#pragma once

// Benchmark wrappers for TCD / OTCD. Mirrors the kcore_hb test pattern:
//   - warmup rounds (untimed) then FLAGS_rounds timed rounds
//   - prints one line per round and a final `avg_time_s=` line that
//     run_benchmarks.sh greps into the CSV.
//
// Two algorithms are exposed:
//   tcd  : baseline temporal core decomposition
//   otcd : optimized temporal core decomposition (PoR/PoU/PoL pruning)
//
// Both are TEMPORAL-only and TIMESTAMP-graph-only. The dispatcher in
// run_benchmarks.cpp will print a [bench_section_skip] line for any
// (interval) or (static-mode) combination.
//
// Flags:
//   --tcd_k=N         k-value passed to Decomp; default 10
//   --tcd_scope=...   "single" (default; one Decomp on the full window) or
//                     "sweep" (enumerate every subinterval [ts, te])

#include <string>

#include "algorithms/algo/kcore.h"
#include "algorithms/algo/tcd.h"

DEFINE_int32(tcd_k, 10,
             "k-value for the temporal k-core decomposition (TCD/OTCD)");
DEFINE_string(tcd_scope, "single",
              "TCD/OTCD scope: 'single' = one decomposition on the full "
              "window, 'sweep' = enumerate all subintervals (original paper)");

namespace tcd_internal {

inline bool ScopeIsSweep() {
  return FLAGS_tcd_scope == "sweep";
}

inline void EmitConfig(const std::string& tag, int32_t ts_start, int32_t ts_end,
                       const tcd::TCDEngine& eng) {
  std::cout << tag << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << FLAGS_tcd_k
            << " scope=" << FLAGS_tcd_scope
            << " window_arcs=" << eng.num_window_arcs()
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp\n";
}

template <class Fn>
inline tcd::TCDResult RunOneRound(Fn&& fn) {
  return fn();
}

}  // namespace tcd_internal

inline void RunTimestampTemporalTCDBenchmark(const TGraph& G,
                                             int32_t ts_start,
                                             int32_t ts_end) {
  const bool sweep = tcd_internal::ScopeIsSweep();
  const int k = FLAGS_tcd_k;

  // The engine extracts edges once; each round just resets the TEL.
  tcd::TCDEngine eng(G, ts_start, ts_end);
  tcd_internal::EmitConfig("[tcd]", ts_start, ts_end, eng);

  auto run_once = [&]() {
    return sweep ? eng.RunSweepTCD(k) : eng.RunSingle(k);
  };

  RunWarmup("[tcd]", [&]() { return run_once(); });

  double total_time = 0.0;
  tcd::TCDResult last{};
  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    last = run_once();
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    std::cout << "[tcd] round=" << r
              << " largest_core=" << last.largest_core
              << " cells_accessed=" << last.cells_accessed
              << " time_s=" << elapsed << "\n";
  }
  double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
  std::cout << "[tcd] avg_time_s=" << avg
            << " largest_core=" << last.largest_core
            << " cells_accessed=" << last.cells_accessed << "\n";
}

inline void RunTimestampTemporalOTCDBenchmark(const TGraph& G,
                                              int32_t ts_start,
                                              int32_t ts_end) {
  const bool sweep = tcd_internal::ScopeIsSweep();
  const int k = FLAGS_tcd_k;

  tcd::TCDEngine eng(G, ts_start, ts_end);
  tcd_internal::EmitConfig("[otcd]", ts_start, ts_end, eng);

  auto run_once = [&]() {
    // In single scope OTCD == TCD (both call Decomp once).
    return sweep ? eng.RunSweepOTCD(k) : eng.RunSingle(k);
  };

  RunWarmup("[otcd]", [&]() { return run_once(); });

  double total_time = 0.0;
  tcd::TCDResult last{};
  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    last = run_once();
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    std::cout << "[otcd] round=" << r
              << " largest_core=" << last.largest_core
              << " cells_accessed=" << last.cells_accessed
              << " sqz=" << last.sqz << " rlc=" << last.rlc
              << " tag=" << last.tag
              << " por=" << last.por << " pou=" << last.pou
              << " pol=" << last.pol
              << " time_s=" << elapsed << "\n";
  }
  double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
  std::cout << "[otcd] avg_time_s=" << avg
            << " largest_core=" << last.largest_core
            << " cells_accessed=" << last.cells_accessed << "\n";
}

// ------------------- Fixed-k k-core (k-subgraph) -------------------------
//
// "kcore_k" benchmark: instead of finding the largest k where a k-core
// exists (peeling all the way like kcore_hb), this computes just the
// k-core for a specific k (from --tcd_k). Uses the same parlay-based
// dataflow as TemporalKCore so the timings are directly comparable.
// The output line still uses `largest_core=` so it slots into the same
// CSV column — it just holds the size of the k-subgraph rather than the
// maximum core number.

inline void RunTimestampTemporalKCoreKBenchmark(const TGraph& G,
                                                int32_t ts_start,
                                                int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);
  const uintV K = (uintV)FLAGS_tcd_k;

  std::cout << "[temporal_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=timestamp\n";

  RunWarmup("[temporal_kcore_k]", [&]() {
    return TemporalKCoreFixed<TGraph, TEdge, Pred>(G, preds, K);
  });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = TemporalKCoreFixed<TGraph, TEdge, Pred>(G, preds, K);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;
    std::cout << "[temporal_kcore_k] round=" << r
              << " largest_core=" << result.kcore_size
              << " k=" << K << " time_s=" << elapsed << "\n";
  }
  std::cout << "[temporal_kcore_k] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_size << " k=" << K << "\n";
}

inline void RunIntervalTemporalKCoreKBenchmark(const IvGraph& G,
                                               int32_t ts_start,
                                               int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  const uintV K = (uintV)FLAGS_tcd_k;

  std::cout << "[temporal_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=interval\n";

  RunWarmup("[temporal_kcore_k]", [&]() {
    return TemporalKCoreFixed<IvGraph, IvEdge, IvPred>(G, preds, K);
  });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = TemporalKCoreFixed<IvGraph, IvEdge, IvPred>(G, preds, K);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;
    std::cout << "[temporal_kcore_k] round=" << r
              << " largest_core=" << result.kcore_size
              << " k=" << K << " time_s=" << elapsed << "\n";
  }
  std::cout << "[temporal_kcore_k] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_size << " k=" << K << "\n";
}

inline void RunTimestampStaticKCoreKBenchmark(const TGraph& G,
                                              int32_t ts_start,
                                              int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);
  const uintV K = (uintV)FLAGS_tcd_k;

  std::cout << "[static_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=timestamp\n";

  RunWarmup("[static_kcore_k]",
            [&]() { return StaticKCoreFixed(SG, K); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = StaticKCoreFixed(SG, K);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;
    std::cout << "[static_kcore_k] round=" << r
              << " largest_core=" << result.kcore_size
              << " k=" << K << " time_s=" << elapsed << "\n";
  }
  std::cout << "[static_kcore_k] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_size
            << " k=" << K << " extract_s=" << extract_time << "\n";
}

inline void RunIntervalStaticKCoreKBenchmark(const IvGraph& G,
                                             int32_t ts_start,
                                             int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);
  const uintV K = (uintV)FLAGS_tcd_k;

  std::cout << "[static_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=interval\n";

  RunWarmup("[static_kcore_k]",
            [&]() { return StaticKCoreFixed(SG, K); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = StaticKCoreFixed(SG, K);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;
    std::cout << "[static_kcore_k] round=" << r
              << " largest_core=" << result.kcore_size
              << " k=" << K << " time_s=" << elapsed << "\n";
  }
  std::cout << "[static_kcore_k] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_size
            << " k=" << K << " extract_s=" << extract_time << "\n";
}
