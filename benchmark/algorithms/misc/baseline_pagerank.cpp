#include <cmath>

#include "algorithms/bench_common.h"

DEFINE_uint32(max_iters, 20, "maximum PageRank iterations");
DEFINE_double(damping, 0.85, "PageRank damping factor");
DEFINE_double(epsilon, 1e-6, "convergence threshold (L1 norm)");

struct PageRankResult {
  parlay::sequence<double> ranks;
  int iterations;
};

PageRankResult BaselinePageRank(const StaticCSR& G) {
  uintV n = G.n;
  double damping = FLAGS_damping;
  double one_over_n = 1.0 / n;
  double added_constant = (1.0 - damping) * one_over_n;

  auto p_curr = parlay::tabulate<double>(n, [&](size_t) { return one_over_n; });
  auto p_next = parlay::sequence<double>(n, 0.0);

  int iter = 0;
  for (; iter < (int)FLAGS_max_iters; iter++) {
    parlay::parallel_for(0, (size_t)n, [&](size_t i) { p_next[i] = 0.0; });

    // Spread phase: distribute p_curr[u]/degree[u] to each neighbor.
    parlay::parallel_for(0, (size_t)n, [&](size_t u) {
      size_t deg = G.offsets[u + 1] - G.offsets[u];
      if (deg == 0) return;
      double contrib = p_curr[u] / (double)deg;
      for (size_t i = G.offsets[u]; i < G.offsets[u + 1]; i++) {
        write_add(&p_next[G.edges[i]], contrib);
      }
    });

    // Apply damping factor.
    parlay::parallel_for(0, (size_t)n, [&](size_t i) {
      p_next[i] = damping * p_next[i] + added_constant;
    });

    // Check convergence via L1 norm.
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

  std::cout << "[baseline_pagerank] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[baseline_pagerank] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

  std::cout << "[baseline_pagerank] ts_window=[" << FLAGS_ts_start << ","
            << FLAGS_ts_end << "]"
            << " max_iters=" << FLAGS_max_iters
            << " damping=" << FLAGS_damping
            << " epsilon=" << FLAGS_epsilon
            << " rounds=" << FLAGS_rounds << "\n";

  std::cout << "[baseline_pagerank] Extracting static snapshot...\n";
  auto t_ext0 = Clock::now();
  auto snapshot = ExtractSnapshot(G, preds);
  auto t_ext1 = Clock::now();
  std::cout << "[baseline_pagerank] snapshot_m=" << snapshot.m()
            << " extract_s=" << SecondsSince(t_ext0, t_ext1) << "\n";

  double total_time = 0.0;
  int last_iters = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = BaselinePageRank(snapshot);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_iters = result.iterations;
    std::cout << "[baseline_pagerank] round=" << r
              << " iters=" << result.iterations
              << " time_s=" << elapsed << "\n";

    // Print top-5 vertices by PageRank on last round.
    if (r == FLAGS_rounds - 1) {
      uintV nv = G.num_vertices();
      auto indices = parlay::tabulate<uintV>(nv, [](size_t i) { return (uintV)i; });
      parlay::sort_inplace(indices, [&](uintV a, uintV b) {
        return result.ranks[a] > result.ranks[b];
      });
      size_t top_k = std::min((size_t)5, (size_t)nv);
      std::cout << "[baseline_pagerank] top-" << top_k << ":";
      for (size_t i = 0; i < top_k; i++) {
        std::cout << " v" << indices[i] << "=" << result.ranks[indices[i]];
      }
      std::cout << "\n";
    }
  }

  std::cout << "[baseline_pagerank] avg_time_s=" << (total_time / FLAGS_rounds)
            << " converged_iters=" << last_iters << "\n";
  return 0;
}
