#include <climits>

#include "algorithms/bench_common.h"

struct SSSPResult {
  parlay::sequence<int> dist;
  size_t reachable;
  int iterations;
};

SSSPResult TemporalSSSP(uintV source, const TGraph& G,
                         const std::vector<Pred>& preds) {
  uintV n = G.num_vertices();
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  // Frontier-based Bellman-Ford.
  VertexSet frontier(1, source);

  int iter = 0;
  while (!frontier.empty() && iter < (int)n - 1) {
    // vertex_map: for each frontier vertex, collect its temporal edges.
    auto edge_sets = G.vertex_map(frontier, [&](uintV u) {
      return G.get_edges(u, preds);
    });
    auto all_edges = parlay::flatten(edge_sets);

    // edge_map: relax each edge, return destination if improved.
    auto candidates = G.edge_map(all_edges, [&](const TEdge& e) -> uintV {
      int new_dist = dist[e.u] + e.w;
      if (write_min(&dist[e.v], new_dist)) {
        return e.v;
      }
      return kNoVertex;
    });

    // Filter and deduplicate next frontier.
    auto next = parlay::filter(candidates,
                               [](uintV v) { return v != kNoVertex; });
    frontier = parlay::remove_duplicates(next);
    iter++;
  }

  VertexSet all = AllVertices(n);
  auto reachable_flags = G.vertex_map(all, [&](uintV i) -> size_t {
    return dist[i] < INF ? 1 : 0;
  });
  size_t reachable = parlay::reduce(reachable_flags, parlay::addm<size_t>());

  return {std::move(dist), reachable, iter};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_sssp] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[temporal_sssp] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
  uintV source = FLAGS_source;

  std::cout << "[temporal_sssp] source=" << source
            << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
            << " rounds=" << FLAGS_rounds << "\n";

  RunWarmup("[temporal_sssp]", [&]() { return TemporalSSSP(source, G, preds); });

  double total_time = 0.0;
  size_t last_reachable = 0;
  int last_iters = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = TemporalSSSP(source, G, preds);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_reachable = result.reachable;
    last_iters = result.iterations;
    std::cout << "[temporal_sssp] round=" << r
              << " reachable=" << result.reachable
              << " iters=" << result.iterations
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
            << " reachable=" << last_reachable
            << " iters=" << last_iters << "\n";
  return 0;
}
