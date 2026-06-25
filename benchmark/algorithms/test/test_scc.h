#pragma once
#include "algorithms/algo/scc.h"

void RunTimestampTemporalSCCBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_scc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (FLAGS_bidirectional) {
      std::cerr
          << "[temporal_scc] Warning: SCC requires directed graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_scc]", [&]() { return TemporalSCC<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalSCC<TGraph, TEdge, Pred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[temporal_scc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_scc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
}
void RunIntervalTemporalSCCBenchmark(const IvGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_scc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (FLAGS_bidirectional) {
      std::cerr
          << "[temporal_scc] Warning: SCC requires directed graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_scc]", [&]() { return TemporalSCC<IvGraph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalSCC<IvGraph, IvEdge, IvPred>(G, preds);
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

    std::cout << "[temporal_scc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
}

void RunTimestampStaticSCCBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_scc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (FLAGS_bidirectional) {
      std::cerr << "[static_scc] Warning: SCC requires directed graph. "
                   "Consider using --bidirectional=true.\n";
    }
}

void RunIntervalStaticSCCBenchmark(const IvGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_scc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (FLAGS_bidirectional) {
      std::cerr << "[static_scc] Warning: SCC requires directed graph. "
                   "Consider using --bidirectional=true.\n";
    }
}