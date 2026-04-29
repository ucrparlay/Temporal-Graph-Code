#include "algorithms/algo/pagerank.h"

DEFINE_uint32(max_iters, 20, "maximum PageRank iterations");
DEFINE_double(damping, 0.85, "PageRank damping factor");
DEFINE_double(epsilon, 1e-6, "convergence threshold (L1 norm)");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_pagerank] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_pagerank] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_pagerank] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " max_iters=" << FLAGS_max_iters
              << " damping=" << FLAGS_damping
              << " epsilon=" << FLAGS_epsilon
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    RunWarmup("[temporal_pagerank]", [&]() { return TemporalPageRank<TGraph, TEdge, Pred>(G, preds, (int)FLAGS_max_iters, FLAGS_damping, FLAGS_epsilon); });

    double total_time = 0.0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalPageRank<TGraph, TEdge, Pred>(
    G, preds, (int)FLAGS_max_iters, FLAGS_damping, FLAGS_epsilon);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_iters = result.iterations;
      std::cout << "[temporal_pagerank] round=" << r
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";

      if (r == FLAGS_rounds - 1) {
        uintV nv = G.num_vertices();
        auto indices = parlay::tabulate<uintV>(nv, [](size_t i) { return (uintV)i; });
        parlay::sort_inplace(indices, [&](uintV a, uintV b)->bool {
          return result.ranks[a] > result.ranks[b];
        });
        size_t top_k = std::min((size_t)5, (size_t)nv);
        std::cout << "[temporal_pagerank] top-" << top_k << ":";
        for (size_t i = 0; i < top_k; i++) {
          std::cout << " v" << indices[i] << "=" << result.ranks[indices[i]];
        }
        std::cout << "\n";
      }
    }

    std::cout << "[temporal_pagerank] avg_time_s=" << (total_time / FLAGS_rounds)
              << " converged_iters=" << last_iters << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_pagerank] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds =  MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_pagerank] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " max_iters=" << FLAGS_max_iters
              << " damping=" << FLAGS_damping
              << " epsilon=" << FLAGS_epsilon
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[temporal_pagerank]", [&]() { return TemporalPageRank<IvGraph, IvEdge, IvPred>(G, preds, (int)FLAGS_max_iters, FLAGS_damping, FLAGS_epsilon); });

    double total_time = 0.0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalPageRank<IvGraph, IvEdge, IvPred>(
    G, preds, (int)FLAGS_max_iters, FLAGS_damping, FLAGS_epsilon);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_iters = result.iterations;
      std::cout << "[temporal_pagerank] round=" << r
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";

      if (r == FLAGS_rounds - 1) {
        uintV nv = G.num_vertices();
        auto indices = parlay::tabulate<uintV>(nv, [](size_t i) { return (uintV)i; });
        parlay::sort_inplace(indices, [&](uintV a, uintV b)->bool {
          return result.ranks[a] > result.ranks[b];
        });
        size_t top_k = std::min((size_t)5, (size_t)nv);
        std::cout << "[temporal_pagerank] top-" << top_k << ":";
        for (size_t i = 0; i < top_k; i++) {
          std::cout << " v" << indices[i] << "=" << result.ranks[indices[i]];
        }
        std::cout << "\n";
      }
    }

    std::cout << "[temporal_pagerank] avg_time_s=" << (total_time / FLAGS_rounds)
              << " converged_iters=" << last_iters << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}