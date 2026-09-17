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
// Currently the benchmark runs only the single-window decomposition
// (one Decomp per round on the full query window). The sweep mode that
// enumerates every subinterval is still implemented in tcd.h but is
// not wired into the benchmark.
//
// Flags:
//   --tcd_k=N         k-value passed to Decomp; default 10

#include <string>

#include "algorithms/algo/kcore.h"
#include "algorithms/algo/tcd.h"

DEFINE_int32(tcd_k, 10,
             "k-value for the temporal k-core decomposition (TCD/OTCD)");

DEFINE_string(kcore_k_impl, "auto",
              "kcore_k implementation: 'auto' = use the sampling engine only "
              "when some vertex has degree >= k + kcore_k_sample_slack "
              "(mirrors the sample_threshold gate of the original sampled "
              "decomposition), otherwise the plain filter loop; 'sampled' / "
              "'simple' force one engine. Results are identical; only the "
              "schedule differs.");

DEFINE_int32(kcore_k_sample_slack, 20000,
             "degree slack above k required to enable sampling: a vertex is "
             "sampled (and 'auto' picks the sampling engine) only if its "
             "deduplicated window degree exceeds k by at least this");

inline kcore_fixed_sampled::KCoreKImpl KCoreKImplFromFlag() {
  using I = kcore_fixed_sampled::KCoreKImpl;
  if (FLAGS_kcore_k_impl == "simple") return I::kSimple;
  if (FLAGS_kcore_k_impl == "sampled") return I::kSampled;
  return I::kAuto;
}

namespace tcd_internal {

inline void EmitConfig(const std::string& tag, int32_t ts_start, int32_t ts_end,
                       const tcd::TCDEngine& eng) {
  std::cout << tag << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << FLAGS_tcd_k
            << " window_arcs=" << eng.num_window_arcs()
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp\n";
}

}  // namespace tcd_internal

inline void RunTimestampTemporalTCDBenchmark(const TGraph& G,
                                             int32_t ts_start,
                                             int32_t ts_end) {
  const int k = FLAGS_tcd_k;

  // The engine extracts edges once; each round just resets the TEL.
  tcd::TCDEngine eng(G, ts_start, ts_end);
  tcd_internal::EmitConfig("[tcd]", ts_start, ts_end, eng);

  RunWarmup("[tcd]", [&]() { return eng.RunSingle(k); });

  double total_time = 0.0;
  tcd::TCDResult last{};
  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    last = eng.RunSingle(k);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    std::cout << "[tcd] round=" << r
              << " largest_core=" << last.largest_core
              << " time_s=" << elapsed << "\n";
  }
  double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
  std::cout << "[tcd] avg_time_s=" << avg
            << " largest_core=" << last.largest_core << "\n";
}

// Without sweep, OTCD's pruning machinery is inert and the call collapses
// to the same RunSingle(k) as TCD. Kept as a separate benchmark entry so
// the algos= list and CSV schema stay stable; once sweep is wired back in,
// this is where the OTCD-specific counters show up again.
inline void RunTimestampTemporalOTCDBenchmark(const TGraph& G,
                                              int32_t ts_start,
                                              int32_t ts_end) {
  const int k = FLAGS_tcd_k;

  tcd::TCDEngine eng(G, ts_start, ts_end);
  tcd_internal::EmitConfig("[otcd]", ts_start, ts_end, eng);

  RunWarmup("[otcd]", [&]() { return eng.RunSingle(k); });

  double total_time = 0.0;
  tcd::TCDResult last{};
  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    last = eng.RunSingle(k);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    std::cout << "[otcd] round=" << r
              << " largest_core=" << last.largest_core
              << " time_s=" << elapsed << "\n";
  }
  double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
  std::cout << "[otcd] avg_time_s=" << avg
            << " largest_core=" << last.largest_core << "\n";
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
  const auto impl = KCoreKImplFromFlag();
  auto run_once = [&]() {
    return TemporalKCoreFixedSelect<TGraph, TEdge, Pred>(
        G, preds, K, impl, (uintV)FLAGS_kcore_k_sample_slack);
  };

  std::cout << "[temporal_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " impl=" << FLAGS_kcore_k_impl
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=timestamp\n";

  RunWarmup("[temporal_kcore_k]", [&]() { return run_once(); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = run_once();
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

template <class Graph>
inline void RunIntervalTemporalKCoreKBenchmark(const Graph& G,
                                               int32_t ts_start,
                                               int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  const uintV K = (uintV)FLAGS_tcd_k;
  const auto impl = KCoreKImplFromFlag();
  auto run_once = [&]() {
    return TemporalKCoreFixedSelect<Graph, IvEdge, IvPred>(
        G, preds, K, impl, (uintV)FLAGS_kcore_k_sample_slack);
  };

  std::cout << "[temporal_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " impl=" << FLAGS_kcore_k_impl
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=interval\n";

  RunWarmup("[temporal_kcore_k]", [&]() { return run_once(); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = run_once();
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

  const auto impl = KCoreKImplFromFlag();
  auto run_once = [&]() {
    return StaticKCoreFixedSelect(SG, K, impl,
                                  (uintV)FLAGS_kcore_k_sample_slack);
  };

  std::cout << "[static_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " impl=" << FLAGS_kcore_k_impl
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=timestamp\n";

  RunWarmup("[static_kcore_k]", [&]() { return run_once(); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = run_once();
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

template <class Graph>
inline void RunIntervalStaticKCoreKBenchmark(const Graph& G,
                                             int32_t ts_start,
                                             int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);
  const uintV K = (uintV)FLAGS_tcd_k;

  const auto impl = KCoreKImplFromFlag();
  auto run_once = [&]() {
    return StaticKCoreFixedSelect(SG, K, impl,
                                  (uintV)FLAGS_kcore_k_sample_slack);
  };

  std::cout << "[static_kcore_k] ts_window=[" << ts_start << "," << ts_end
            << "]" << " k=" << K
            << " impl=" << FLAGS_kcore_k_impl
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << " graph_type=interval\n";

  RunWarmup("[static_kcore_k]", [&]() { return run_once(); });

  double total_time = 0.0;
  uintV last_size = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = run_once();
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
