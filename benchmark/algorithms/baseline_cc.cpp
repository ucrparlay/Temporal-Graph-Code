#include "algorithms/bench_common.h"

struct CCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

CCResult BaselineCC(const StaticCSR& G) {
  uintV n = G.n;

  // Label propagation
  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    parlay::parallel_for(0, (size_t)n, [&](size_t u) {
      for (size_t i = G.offsets[u]; i < G.offsets[u + 1]; i++) {
        uintV v = G.edges[i];
        if (write_min(&ids[v], ids[u])) {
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

  std::cout << "[baseline_cc] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[baseline_cc] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

  std::cout << "[baseline_cc] ts_window=[" << FLAGS_ts_start << ","
            << FLAGS_ts_end << "]"
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << "\n";

  if (!FLAGS_bidirectional) {
    std::cerr
        << "[baseline_cc] Warning: CC requires undirected graph. "
           "Consider using --bidirectional=true.\n";
  }

  std::cout << "[baseline_cc] Extracting static snapshot...\n";
  auto t_ext0 = Clock::now();
  auto snapshot = ExtractSnapshot(G, preds);
  auto t_ext1 = Clock::now();
  std::cout << "[baseline_cc] snapshot_m=" << snapshot.m()
            << " extract_s=" << SecondsSince(t_ext0, t_ext1) << "\n";

  double total_time = 0.0;
  size_t last_num_comp = 0;
  size_t last_largest = 0;
  int last_iters = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = BaselineCC(snapshot);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_num_comp = result.num_components;
    last_largest = result.largest_component;
    last_iters = result.iterations;
    std::cout << "[baseline_cc] round=" << r
              << " components=" << result.num_components
              << " largest=" << result.largest_component
              << " iters=" << result.iterations
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[baseline_cc] avg_time_s=" << (total_time / FLAGS_rounds)
            << " components=" << last_num_comp
            << " largest=" << last_largest
            << " iters=" << last_iters << "\n";
  return 0;
}
