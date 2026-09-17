#include "algorithms/algo/pagerank.h"
void RunTimestampTemporalPageRankBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_pagerank] ts_window=[" << ts_start << ","
              << ts_end << "]"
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
}
template <class Graph>
void RunIntervalTemporalPageRankBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds =  MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_pagerank] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " max_iters=" << FLAGS_max_iters
              << " damping=" << FLAGS_damping
              << " epsilon=" << FLAGS_epsilon
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[temporal_pagerank]", [&]() { return TemporalPageRank<Graph, IvEdge, IvPred>(G, preds, (int)FLAGS_max_iters, FLAGS_damping, FLAGS_epsilon); });

    double total_time = 0.0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalPageRank<Graph, IvEdge, IvPred>(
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
}
void RunTimestampStaticPageRankBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_pagerank] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " max_iters=" << FLAGS_max_iters
              << " damping=" << FLAGS_damping
              << " epsilon=" << FLAGS_epsilon
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    RunWarmup("[static_pagerank]", [&]() { return StaticPageRank(SG); });

    double total_time = 0.0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticPageRank(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_iters = result.iterations;
      std::cout << "[static_pagerank] round=" << r
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";

      if (r == FLAGS_rounds - 1) {
        uintV nv = SG.num_vertices();
        auto indices = parlay::tabulate<uintV>(nv, [](size_t i) { return (uintV)i; });
        parlay::sort_inplace(indices, [&](uintV a, uintV b) {
          return result.ranks[a] > result.ranks[b];
        });
        size_t top_k = std::min((size_t)5, (size_t)nv);
        std::cout << "[static_pagerank] top-" << top_k << ":";
        for (size_t i = 0; i < top_k; i++) {
          std::cout << " v" << indices[i] << "=" << result.ranks[indices[i]];
        }
        std::cout << "\n";
      }
    }

    std::cout << "[static_pagerank] avg_time_s=" << (total_time / FLAGS_rounds)
              << " converged_iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}
template <class Graph>
void RunIntervalStaticPageRankBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_pagerank] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " max_iters=" << FLAGS_max_iters
              << " damping=" << FLAGS_damping
              << " epsilon=" << FLAGS_epsilon
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[static_pagerank]", [&]() { return StaticPageRank(SG); });

    double total_time = 0.0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticPageRank(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_iters = result.iterations;
      std::cout << "[static_pagerank] round=" << r
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";

      if (r == FLAGS_rounds - 1) {
        uintV nv = SG.num_vertices();
        auto indices = parlay::tabulate<uintV>(nv, [](size_t i) { return (uintV)i; });
        parlay::sort_inplace(indices, [&](uintV a, uintV b) {
          return result.ranks[a] > result.ranks[b];
        });
        size_t top_k = std::min((size_t)5, (size_t)nv);
        std::cout << "[static_pagerank] top-" << top_k << ":";
        for (size_t i = 0; i < top_k; i++) {
          std::cout << " v" << indices[i] << "=" << result.ranks[indices[i]];
        }
        std::cout << "\n";
      }
    }

    std::cout << "[static_pagerank] avg_time_s=" << (total_time / FLAGS_rounds)
              << " converged_iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
}