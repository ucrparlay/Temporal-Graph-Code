#include <climits>

#include "algorithms/static/static_common.h"

struct SSSPResult {
  parlay::sequence<int> dist;
  size_t reachable;
  int iterations;
};

// Unit-weight Bellman-Ford on the static extracted graph.
SSSPResult StaticSSSP(uintV source, const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  VertexSet frontier(1, source);

  int iter = 0;
  while (!frontier.empty() && iter < (int)n - 1) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          int du = dist[u];
          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            int new_dist = du + 1;  // unit weight
            if (write_min(&dist[v], new_dist)) return v;
            return kNoVertex;
          });
        }));

    auto next = parlay::filter(next_candidates,
                               [](uintV v) { return v != kNoVertex; });
    frontier = parlay::remove_duplicates(next);
    iter++;
  }

  auto reachable_flags = parlay::tabulate<size_t>(n, [&](size_t i) {
    return dist[i] < INF ? 1 : 0;
  });
  size_t reachable = parlay::reduce(reachable_flags, parlay::addm<size_t>());

  return {std::move(dist), reachable, iter};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[static_sssp] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_sssp] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    uintV source = FLAGS_source;
    std::cout << "[static_sssp] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    RunWarmup("[static_sssp]", [&]() { return StaticSSSP(source, SG); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticSSSP(source, SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[static_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_sssp] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    uintV source = FLAGS_source;
    std::cout << "[static_sssp] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    RunWarmup("[static_sssp]", [&]() { return StaticSSSP(source, SG); });

    double total_time = 0.0;
    size_t last_reachable = 0;
    int last_iters = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticSSSP(source, SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reachable = result.reachable;
      last_iters = result.iterations;
      std::cout << "[static_sssp] round=" << r
                << " reachable=" << result.reachable
                << " iters=" << result.iterations
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reachable=" << last_reachable
              << " iters=" << last_iters
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
