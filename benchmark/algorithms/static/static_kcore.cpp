#include "algorithms/static/static_common.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

KCoreResult StaticKCore(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)SG.degree((uintV)u); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  VertexSet active_set = AllVertices(n);

  uintV largest_core = 0;

  while (!active_set.empty()) {
    int min_deg = parlay::reduce(
        parlay::map(active_set, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<int>());
    uintV k = (uintV)min_deg + 1;

    while (true) {
      auto to_remove = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
        uintV v = to_remove[i];
        core_numbers[v] = k - 1;
        degrees[v] = -1;
      });

      // Decrement neighbors' degrees
      parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
        uintV u = to_remove[i];
        size_t deg = SG.degree(u);
        const uintV* nbrs = SG.neighbors(u);
        for (size_t j = 0; j < deg; j++) {
          if (degrees[nbrs[j]] >= 0) {
            __sync_fetch_and_add(&degrees[nbrs[j]], -1);
          }
        }
      });

      active_set = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] >= 0;
      });
    }

    largest_core = k - 1;
  }

  return {std::move(core_numbers), largest_core};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[static_kcore] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_kcore] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_kcore] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore]", [&]() { return StaticKCore(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCore(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_kcore] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_kcore] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore]", [&]() { return StaticKCore(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCore(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
