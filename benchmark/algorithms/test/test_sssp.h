#include"algorithms/algo/sssp.h"


void RunTimestampTemporalSSSPBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds =MakeWindowPredicates(ts_start, ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_sssp] source=" << source
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    RunWarmup("[temporal_sssp]", [&]() { return TemporalSSSP<TGraph, TEdge, Pred>(source, G, preds); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalSSSP<TGraph, TEdge, Pred>(source, G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[temporal_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters << "\n";

}
template <class Graph>
void RunIntervalTemporalSSSPBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_sssp] source=" << source
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[temporal_sssp]", [&]() { return TemporalSSSP<Graph, IvEdge, IvPred>(source, G, preds); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalSSSP<Graph, IvEdge, IvPred>(source, G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[temporal_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters << "\n";
}

void RunTimestampStaticSSSPBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    uintV source = FLAGS_source;
    std::cout << "[static_sssp] source=" << source
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    RunWarmup("[static_sssp]", [&]() { return StaticSSSP(source, SG); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticSSSP(source, SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[static_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}
template <class Graph>
void RunIntervalStaticSSSPBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    uintV source = FLAGS_source;
    std::cout << "[static_sssp] source=" << source
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[static_sssp]", [&]() { return StaticSSSP(source, SG); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticSSSP(source, SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[static_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}
              