#include "../algo/sssp.h"
#include "algorithms/bench_common.h"

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_sssp] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_sssp] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds =MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_sssp] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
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
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_sssp] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_sssp] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[temporal_sssp]", [&]() { return TemporalSSSP<IvGraph, IvEdge, IvPred>(source, G, preds); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalSSSP<IvGraph, IvEdge, IvPred>(source, G, preds);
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
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}