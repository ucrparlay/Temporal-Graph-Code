#include "algorithms/bench_common.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

KCoreResult BaselineKCore(const StaticCSR& G) {
  uintV n = G.n;

  // Precompute adjacency lists from CSR.
  auto adj = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    size_t start = G.offsets[u], end = G.offsets[u + 1];
    return parlay::tabulate<uintV>(end - start, [&](size_t j) {
      return G.edges[start + j];
    });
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

      parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
        uintV v = to_remove[i];
        core_numbers[v] = k - 1;
        degrees[v] = -1;
      });

      // Decrement degrees of neighbors of removed vertices.
      auto neighbor_sets = parlay::map(to_remove, [&](uintV u) -> const parlay::sequence<uintV>& {
        return adj[u];
      });
      auto all_neighbors = parlay::flatten(neighbor_sets);

      parlay::parallel_for(0, all_neighbors.size(), [&](size_t i) {
        uintV v = all_neighbors[i];
        if (degrees[v] >= 0) {
          __sync_fetch_and_add(&degrees[v], -1);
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

  std::cout << "[baseline_kcore] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[baseline_kcore] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

  std::cout << "[baseline_kcore] ts_window=[" << FLAGS_ts_start << ","
            << FLAGS_ts_end << "]"
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << "\n";

  if (!FLAGS_bidirectional) {
    std::cerr
        << "[baseline_kcore] Warning: KCore assumes symmetric graph. "
           "Consider using --bidirectional=true.\n";
  }

  std::cout << "[baseline_kcore] Extracting static snapshot...\n";
  auto t_ext0 = Clock::now();
  auto snapshot = ExtractSnapshot(G, preds);
  auto t_ext1 = Clock::now();
  std::cout << "[baseline_kcore] snapshot_m=" << snapshot.m()
            << " extract_s=" << SecondsSince(t_ext0, t_ext1) << "\n";

  double total_time = 0.0;
  uintV last_largest = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = BaselineKCore(snapshot);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_largest = result.largest_core;
    std::cout << "[baseline_kcore] round=" << r
              << " largest_core=" << result.largest_core
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[baseline_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
            << " largest_core=" << last_largest << "\n";
  return 0;
}
