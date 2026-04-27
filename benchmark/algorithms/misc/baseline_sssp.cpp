#include <climits>

#include "algorithms/bench_common.h"

struct SSSPResult {
  parlay::sequence<int> dist;
  size_t reachable;
  int iterations;
};

SSSPResult BaselineSSSP(uintV source, const StaticCSR& G) {
  uintV n = G.n;
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  // Frontier-based Bellman-Ford (weight = 1 for all edges).
  VertexSet frontier(1, source);

  int iter = 0;
  while (!frontier.empty() && iter < (int)n - 1) {
    struct RelaxEdge { uintV v; int new_dist; };
    auto edge_sets = parlay::map(frontier, [&](uintV u) {
      size_t start = G.offsets[u], end = G.offsets[u + 1];
      return parlay::tabulate<RelaxEdge>(end - start, [&](size_t j) {
        return RelaxEdge{G.edges[start + j], dist[u] + 1};
      });
    });
    auto all_edges = parlay::flatten(edge_sets);

    auto candidates = parlay::map(all_edges, [&](const RelaxEdge& re) -> uintV {
      if (write_min(&dist[re.v], re.new_dist)) {
        return re.v;
      }
      return kNoVertex;
    });

    auto next = parlay::filter(candidates,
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

  std::cout << "[baseline_sssp] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[baseline_sssp] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
  uintV source = FLAGS_source;

  std::cout << "[baseline_sssp] source=" << source
            << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
            << " rounds=" << FLAGS_rounds << "\n";

  std::cout << "[baseline_sssp] Extracting static snapshot...\n";
  auto t_ext0 = Clock::now();
  auto snapshot = ExtractSnapshot(G, preds);
  auto t_ext1 = Clock::now();
  std::cout << "[baseline_sssp] snapshot_m=" << snapshot.m()
            << " extract_s=" << SecondsSince(t_ext0, t_ext1) << "\n";

  double total_time = 0.0;
  size_t last_reachable = 0;
  int last_iters = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = BaselineSSSP(source, snapshot);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_reachable = result.reachable;
    last_iters = result.iterations;
    std::cout << "[baseline_sssp] round=" << r
              << " reachable=" << result.reachable
              << " iters=" << result.iterations
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[baseline_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
            << " reachable=" << last_reachable
            << " iters=" << last_iters << "\n";
  return 0;
}
