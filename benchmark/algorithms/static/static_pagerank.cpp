#include <cmath>

#include "algorithms/static/static_common.h"

DEFINE_uint32(max_iters, 20, "maximum PageRank iterations");
DEFINE_double(damping, 0.85, "PageRank damping factor");
DEFINE_double(epsilon, 1e-6, "convergence threshold (L1 norm)");

struct PageRankResult {
  parlay::sequence<double> ranks;
  int iterations;
};

PageRankResult StaticPageRank(const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  double damping = FLAGS_damping;
  double one_over_n = 1.0 / n;
  double added_constant = (1.0 - damping) * one_over_n;

  auto p_curr = parlay::tabulate<double>(n, [&](size_t) { return one_over_n; });
  auto p_next = parlay::sequence<double>(n, 0.0);

  int iter = 0;
  for (; iter < (int)FLAGS_max_iters; iter++) {
    parlay::parallel_for(0, (size_t)n, [&](size_t i) { p_next[i] = 0.0; });

    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t deg = SG.degree(u);
      if (deg == 0) return;
      double contrib = p_curr[u] / (double)deg;
      const uintV* nbrs = SG.neighbors(u);
      for (size_t i = 0; i < deg; i++) {
        write_add(&p_next[nbrs[i]], contrib);
      }
    });

    parlay::parallel_for(0, (size_t)n, [&](size_t i) {
      p_next[i] = damping * p_next[i] + added_constant;
    });

    auto diffs = parlay::tabulate<double>(n, [&](size_t i) {
      return std::abs(p_next[i] - p_curr[i]);
    });
    double l1_norm = parlay::reduce(diffs, parlay::addm<double>());

    std::swap(p_curr, p_next);
    if (l1_norm < FLAGS_epsilon) {
      iter++;
      break;
    }
  }

  return {std::move(p_curr), iter};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[static_pagerank] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_pagerank] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_pagerank] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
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
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_pagerank] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_pagerank] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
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
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
