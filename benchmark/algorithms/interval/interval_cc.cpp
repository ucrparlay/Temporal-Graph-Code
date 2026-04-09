#include "algorithms/bench_common.h"

struct CCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

template <class GraphT, class EdgeT, class PredT>
CCResult TemporalCC(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  // Label propagation
  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    G.vertex_map(all, [&](uintV u) {
      auto edges = G.get_edges(u, preds);
      G.edge_map(edges, [&](const EdgeT& e) {
        if (write_min(&ids[e.v], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
        return 0;
      });
      return 0;
    });

    changed = any_changed.load(std::memory_order_relaxed);
    iter++;
  }

  auto comp_count = parlay::histogram_by_key(
      parlay::tabulate<uintV>(n, [&](size_t i) { return ids[i]; }));
  size_t num_components = comp_count.size();
  size_t largest = 0;
  for (auto& [id, cnt] : comp_count) {
    if (cnt > largest) largest = cnt;
  }

  return {std::move(ids), num_components, largest, iter};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_cc] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();

    std::cout << "[temporal_cc] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_cc] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_cc] Warning: CC requires undirected graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_cc]", [&]() { return TemporalCC<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalCC<TGraph, TEdge, Pred>(G, preds);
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

    std::cout << "[temporal_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();

    std::cout << "[temporal_cc] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_cc] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_cc] Warning: CC requires undirected graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_cc]", [&]() { return TemporalCC<IvGraph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalCC<IvGraph, IvEdge, IvPred>(G, preds);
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

    std::cout << "[temporal_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}