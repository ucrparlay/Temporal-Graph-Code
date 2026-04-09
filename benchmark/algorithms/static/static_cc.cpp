#include "algorithms/static/static_common.h"

struct CCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

CCResult StaticCC(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);
      for (size_t i = 0; i < deg; i++) {
        if (write_min(&ids[nbrs[i]], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
      }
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

  std::cout << "[static_cc] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_cc] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_cc] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_cc] Warning: CC requires undirected graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_cc]", [&]() { return StaticCC(SG); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticCC(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[static_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_cc] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_cc] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_cc] Warning: CC requires undirected graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_cc]", [&]() { return StaticCC(SG); });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticCC(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_num_comp = result.num_components;
      last_largest = result.largest_component;
      last_iters = result.iterations;
      std::cout << "[static_cc] round=" << r
                << " components=" << result.num_components
                << " largest=" << result.largest_component
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_cc] avg_time_s=" << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
