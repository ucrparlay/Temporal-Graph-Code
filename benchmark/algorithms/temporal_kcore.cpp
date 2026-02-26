/**
  * Temporal K-Core Decomposition in the most naive way
 */

#include "algorithms/bench_common.h"


struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

KCoreResult TemporalKCore(const TGraph& G, const std::vector<Pred>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto degrees = G.vertex_map(all, [&](uintV u) -> int {
    return (int)G.num_neighbors(u, preds);
  });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  auto active = parlay::tabulate<bool>(n, [](size_t) { return true; });

  uintV largest_core = 0;

  for (uintV k = 1; k <= n; k++) {
    while (true) {
      auto to_remove = parlay::filter(all, [&](uintV v) {
        return active[v] && degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      G.vertex_map(to_remove, [&](uintV v) {
        core_numbers[v] = k - 1;
        active[v] = false;
        degrees[v] = 0;
        return 0;
      });

      auto edge_sets = G.vertex_map(to_remove, [&](uintV u) {
        return G.get_edges(u, preds);
      });
      auto all_edges = parlay::flatten(edge_sets);

      G.edge_map(all_edges, [&](const TEdge& e) {
        if (active[e.v]) {
          __sync_fetch_and_add(&degrees[e.v], -1);
        }
        return 0;
      });
    }

    // Check if any active 
    bool any_active = parlay::reduce(
        parlay::map(all, [&](uintV v) -> int { return active[v] ? 1 : 0; }),
        parlay::addm<int>()) > 0;

    if (!any_active) {
      largest_core = k - 1;
      break;
    }
    largest_core = k;
  }

  return {std::move(core_numbers), largest_core};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_kcore] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[temporal_kcore] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

  std::cout << "[temporal_kcore] ts_window=[" << FLAGS_ts_start << ","
            << FLAGS_ts_end << "]"
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << "\n";

  if (!FLAGS_bidirectional) {
    std::cerr
        << "[temporal_kcore] Warning: KCore assumes symmetric graph. "
           "Consider using --bidirectional=true.\n";
  }

  double total_time = 0.0;
  uintV last_largest = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = TemporalKCore(G, preds);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_largest = result.largest_core;
    std::cout << "[temporal_kcore] round=" << r
              << " largest_core=" << result.largest_core
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_largest << "\n";
  return 0;
}
