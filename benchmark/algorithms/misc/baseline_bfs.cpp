#include "algorithms/bench_common.h"

size_t BaselineBFS(uintV source, const StaticCSR& G) {
  uintV n = G.n;
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto neighbor_sets = parlay::map(frontier, [&](uintV u) {
      size_t start = G.offsets[u], end = G.offsets[u + 1];
      return parlay::tabulate<uintV>(end - start, [&](size_t j) {
        return G.edges[start + j];
      });
    });
    auto all_neighbors = parlay::flatten(neighbor_sets);

    auto candidates = parlay::map(all_neighbors, [&](uintV v) -> uintV {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return v;
      }
      return kNoVertex;
    });

    frontier = parlay::filter(candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[baseline_bfs] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[baseline_bfs] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
  uintV source = FLAGS_source;

  std::cout << "[baseline_bfs] source=" << source
            << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
            << " rounds=" << FLAGS_rounds << "\n";

  std::cout << "[baseline_bfs] Extracting static snapshot...\n";
  auto t_ext0 = Clock::now();
  auto snapshot = ExtractSnapshot(G, preds);
  auto t_ext1 = Clock::now();
  std::cout << "[baseline_bfs] snapshot_m=" << snapshot.m()
            << " extract_s=" << SecondsSince(t_ext0, t_ext1) << "\n";

  double total_time = 0.0;
  size_t last_reached = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    size_t reached = BaselineBFS(source, snapshot);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_reached = reached;
    std::cout << "[baseline_bfs] round=" << r << " reached=" << reached
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[baseline_bfs] avg_time_s=" << (total_time / FLAGS_rounds)
            << " reached=" << last_reached << "\n";
  return 0;
}
