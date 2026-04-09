#include "algorithms/bench_common.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

template <class GraphT, class EdgeT, class PredT>
KCoreResult TemporalKCore(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)adj[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  VertexSet active_set = AllVertices(n);

  uintV largest_core = 0;

  while (!active_set.empty()) {
    int min_deg = parlay::reduce(
        parlay::map(active_set, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<int>());
    uintV k = (uintV)min_deg + 1;  // vertices with degree < k will be peeled

    // Peeling
    while (true) {
      auto to_remove = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      G.vertex_map(to_remove, [&](uintV v) {
        core_numbers[v] = k - 1;
        degrees[v] = -1;
        return 0;
      });

      auto edge_sets = G.vertex_map(to_remove, [&](uintV u) -> const EdgeSet<EdgeT>& {
        return adj[u];
      });
      auto all_edges = parlay::flatten(edge_sets);

      G.edge_map(all_edges, [&](const EdgeT& e) {
        if (degrees[e.v] >= 0) {
          __sync_fetch_and_add(&degrees[e.v], -1);
        }
        return 0;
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

  std::cout << "[temporal_kcore] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_kcore] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_kcore] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_kcore] Warning: KCore assumes symmetric graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore]", [&]() { return TemporalKCore<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCore<TGraph, TEdge ,Pred>(G, preds);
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

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_kcore] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_kcore] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_kcore] Warning: KCore assumes symmetric graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore]", [&]() { return TemporalKCore<IvGraph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCore<IvGraph, IvEdge, IvPred>(G, preds);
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

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}