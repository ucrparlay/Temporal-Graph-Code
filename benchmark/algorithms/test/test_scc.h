#pragma once
#include <utility>

#include "algorithms/algo/scc.h"
#include "algorithms/algo/scc_pasgal.h"

DEFINE_string(scc_impl, "pasgal",
              "SCC engine for both modes: 'pasgal' = PASGAL port (trim + "
              "pivot reach + batched multi-reach with hash tables); "
              "'batched' = in-house batched-reachability SCC");

DEFINE_bool(scc_verify, false,
            "run the serial Tarjan SCC once per window (untimed) and print "
            "its component count for cross-checking; slow and recursive — "
            "small graphs only");

// One timed engine run on a prebuilt directed CSR. Returns
// (num_components, largest_scc) and writes the elapsed seconds. For 'pasgal'
// the label counting runs outside the timed region (PASGAL times scc() only;
// its status() print is separate); 'batched' counts internally.
inline std::pair<size_t, size_t> RunSCCEngineOnce(
    const scc_detail::DirectedCSR& H, double* elapsed) {
 // if (FLAGS_scc_impl != "batched") {
    auto t0 = Clock::now();
    auto label = scc_pasgal::RunPasgalSCC(H);
    auto t1 = Clock::now();
    *elapsed = SecondsSince(t0, t1);
    auto stats = scc_pasgal::CountSCCLabels(label);
    return {stats.num_scc, stats.largest_scc};
  //}
  //auto t0 = Clock::now();
 // auto result = scc_detail::BatchedParallelSCCFromCSR(H);
 // auto t1 = Clock::now();
 // *elapsed = SecondsSince(t0, t1);
  //return {result.num_components, result.largest_component};
}

// NOTE: with --bidirectional=true the in-memory graph is symmetrized at load
// time, so every weakly-connected component becomes one SCC and the numbers
// degenerate to CC. Run with --bidirectional=false for meaningful SCC.
inline void WarnIfSymmetrized(const char* tag) {
  if (FLAGS_bidirectional) {
    std::cerr << tag << " Warning: graph was loaded with "
                        "--bidirectional=true; SCC degenerates to CC. Use "
                        "--bidirectional=false for meaningful SCC numbers.\n";
  }
}


template <class GraphT, class EdgeT, class PredT>
inline void RunStaticSCCBenchmarkImpl(
    const GraphT& G,
    const std::vector<PredT>& preds,
    const char* graph_type,
    int32_t ts_start,
    int32_t ts_end) {

  // ==========================================================
  // Stage 1: Build forward + transpose CSR.
  //
  // The builder reports both stages separately:
  //
  //   forward_extract_s : excluded from SCC algorithm time
  //   transpose_s       : included in SCC algorithm time
  //
  // The transpose is constructed once per window query.
  // ==========================================================

  double forward_extract_s = 0.0;
  double transpose_s = 0.0;

  auto H =
      scc_detail::BuildDirectedCSR<GraphT, EdgeT, PredT>(
          G,
          preds,
          &forward_extract_s,
          &transpose_s);

  std::cout
      << "[query_info] window_edges=" << H.m
      << "\n";

  std::cout
      << "[static_scc] ts_window=["
      << ts_start << "," << ts_end << "]"
      << " impl=" << FLAGS_scc_impl
      << " bidirectional="
      << (FLAGS_bidirectional ? "true" : "false")
      << " rounds=" << FLAGS_rounds
      << " graph_type=" << graph_type
      << "\n";

  WarnIfSymmetrized("[static_scc]");

  std::cout
      << "[static_scc_preprocess]"
      << " extract_s=" << forward_extract_s
      << " transpose_s=" << transpose_s
      << "\n";

  // ==========================================================
  // Optional correctness verification.
  //
  // Not included in timed SCC execution.
  // ==========================================================

  if (FLAGS_scc_verify) {
    auto ref =
        TemporalSCC_Tarjan<GraphT, EdgeT, PredT>(
            G, preds);

    std::cout
        << "[static_scc]"
        << " tarjan_components=" << ref.num_components
        << " tarjan_largest=" << ref.largest_component
        << "\n";
  }

  // ==========================================================
  // Warmup.
  //
  // The transpose has already been constructed.
  // Warmup time is NOT included in the final average.
  // ==========================================================

  for (uint32_t w = 0;
       w < FLAGS_warmup_rounds;
       ++w) {

    double elapsed = 0.0;

    (void)RunSCCEngineOnce(H, &elapsed);

    std::cout
        << "[static_scc]"
        << " warmup=" << w
        << " time_s=" << elapsed
        << " pasgal_s=" << elapsed
        << "\n";
  }

  // ==========================================================
  // Timed PASGAL SCC rounds.
  //
  // Each timed round measures PASGAL SCC only.
  //
  // For reporting a single query's total algorithm cost:
  //
  //   transpose_s + PASGAL round time
  //
  // Component statistics remain outside the kernel timer.
  // ==========================================================

  double total_pasgal_time = 0.0;

  size_t last_components = 0;
  size_t last_largest = 0;

  for (uint32_t r = 0;
       r < FLAGS_rounds;
       ++r) {

    double pasgal_elapsed = 0.0;

    auto [components, largest] =
        RunSCCEngineOnce(H, &pasgal_elapsed);

    total_pasgal_time += pasgal_elapsed;

    last_components = components;
    last_largest = largest;

    // Amortized per-query runtime:
    // one transpose + one PASGAL SCC execution.
    const double algorithm_elapsed =
        transpose_s + pasgal_elapsed;

    std::cout
        << "[static_scc]"
        << " round=" << r
        << " components=" << components
        << " largest_scc=" << largest
        << " time_s=" << algorithm_elapsed
        << " pasgal_s=" << pasgal_elapsed
        << " transpose_s=" << transpose_s
        << "\n";
  }

  // ==========================================================
  // Final averages.
  //
  // avg_time_s = transpose + average PASGAL SCC
  //
  // extract_s is NOT included in avg_time_s.
  // ==========================================================

  const double avg_pasgal_s =
      FLAGS_rounds > 0
          ? total_pasgal_time /
                static_cast<double>(FLAGS_rounds)
          : 0.0;

  const double avg_algorithm_s =
      transpose_s + avg_pasgal_s;

  const double avg_end_to_end_s =
      forward_extract_s + avg_algorithm_s;

  std::cout
      << "[static_scc] avg_time_s="
      << avg_algorithm_s

      << " avg_pasgal_s="
      << avg_pasgal_s

      << " transpose_s="
      << transpose_s

      << " extract_s="
      << forward_extract_s

      << " end_to_end_s="
      << avg_end_to_end_s

      << " components="
      << last_components

      << " largest_scc="
      << last_largest

      << "\n";
}


// Temporal mode: window filter + directed CSR build + solve all inside the
// timed region, comparable to the other temporal sections.
template <class GraphT, class EdgeT, class PredT>
inline void RunTemporalSCCBenchmarkImpl(const GraphT& G,
                                        const std::vector<PredT>& preds,
                                        const char* graph_type,
                                        int32_t ts_start, int32_t ts_end) {
  std::cout << "[temporal_scc] ts_window=[" << ts_start << "," << ts_end << "]"
            << " impl=" << FLAGS_scc_impl
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds
            << " graph_type=" << graph_type << "\n";
  WarnIfSymmetrized("[temporal_scc]");

  auto run_once = [&](double* elapsed) -> std::pair<size_t, size_t> {
    auto t0 = Clock::now();
    auto counts = TemporalSCC<GraphT, EdgeT, PredT>(G, preds);
    auto t1 = Clock::now();
    *elapsed = SecondsSince(t0, t1);
    return {counts.num_components, counts.largest_component};
  };

  for (uint32_t w = 0; w < FLAGS_warmup_rounds; w++) {
    double elapsed = 0.0;
    (void)run_once(&elapsed);
    std::cout << "[temporal_scc] warmup=" << w << " time_s=" << elapsed
              << "\n";
  }

  double total_time = 0.0;
  size_t last_components = 0, last_largest = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    double elapsed = 0.0;
    auto [components, largest] = run_once(&elapsed);
    total_time += elapsed;
    last_components = components;
    last_largest = largest;
    std::cout << "[temporal_scc] round=" << r
              << " components=" << components
              << " largest_scc=" << largest
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_scc] avg_time_s="
            << (FLAGS_rounds > 0 ? total_time / FLAGS_rounds : 0.0)
            << " components=" << last_components
            << " largest_scc=" << last_largest << "\n";
}

void RunTimestampTemporalSCCBenchmark(const TGraph& G, int32_t ts_start,
                                      int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);
  RunTemporalSCCBenchmarkImpl<TGraph, TEdge, Pred>(G, preds, "timestamp",
                                                   ts_start, ts_end);
}

void RunTimestampStaticSCCBenchmark(const TGraph& G, int32_t ts_start,
                                    int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);
  RunStaticSCCBenchmarkImpl<TGraph, TEdge, Pred>(G, preds, "timestamp",
                                                 ts_start, ts_end);
}

template <class Graph>
void RunIntervalTemporalSCCBenchmark(const Graph& G, int32_t ts_start,
                                     int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  RunTemporalSCCBenchmarkImpl<Graph, IvEdge, IvPred>(G, preds, "interval",
                                                       ts_start, ts_end);
}

template <class Graph>
void RunIntervalStaticSCCBenchmark(const Graph& G, int32_t ts_start,
                                   int32_t ts_end) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  RunStaticSCCBenchmarkImpl<Graph, IvEdge, IvPred>(G, preds, "interval",
                                                     ts_start, ts_end);
}
