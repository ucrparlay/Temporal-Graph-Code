#pragma once
#include "algorithms/algo/cc.h"

DEFINE_string(static_cc_impl, "ligra",
              "static CC implementation: 'afforest' = sampling union-find "
              "(PASGAL/GAP-style); 'labelprop' = original min-label "
              "propagation. Component counts are identical.");

// Pick the static CC variant.
inline CCResult RunStaticCCImpl(const StaticGraph& SG) {
  return StaticCC(SG);
  if (FLAGS_static_cc_impl == "labelprop") return StaticCC_LabelProp(SG);
  return StaticCC_Afforest(SG);
}

void RunTimestampTemporalCCBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_cc] Warning: CC requires undirected graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_cc]", [&]() { return TemporalCC<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalCC<TGraph, TEdge, Pred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[temporal_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
}
template <class Graph>
void RunIntervalTemporalCCBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_cc] Warning: CC requires undirected graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_cc]", [&]() { 
      //return TemporalCC<IvGraph, IvEdge, IvPred>(G, preds); 
      return TemporalCC_ligra<Graph>(G, preds);
    });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
//      auto result = TemporalCC<IvGraph, IvEdge, IvPred>(G, preds);
      auto result = TemporalCC_ligra<Graph>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[temporal_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
}

void RunTimestampStaticCCBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " impl=" << FLAGS_static_cc_impl
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_cc] Warning: CC requires undirected graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_cc]", [&]() { return RunStaticCCImpl(SG); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = RunStaticCCImpl(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[static_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}

template <class Graph>
void RunIntervalStaticCCBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " impl=" << FLAGS_static_cc_impl
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_cc] Warning: CC requires undirected graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_cc]", [&]() { return RunStaticCCImpl(SG); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = RunStaticCCImpl(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[static_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}