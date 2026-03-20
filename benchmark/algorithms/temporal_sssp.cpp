#include <climits>
#include <queue>

#include "algorithms/bench_common.h"

struct SSSPResult {
  parlay::sequence<int> dist;
  size_t reachable;
};

SSSPResult TemporalSSSP(uintV source, const TGraph& G,
                         const std::vector<Pred>& preds) {
  uintV n = G.num_vertices();
  constexpr int INF = INT32_MAX / 2;

  auto dist = parlay::tabulate<int>(
      n, [&](size_t i) { return (i == source) ? 0 : INF; });

  // Dijkstra with priority queue.
  using PQEntry = std::pair<int, uintV>;  // (distance, vertex)
  std::priority_queue<PQEntry, std::vector<PQEntry>, std::greater<PQEntry>> pq;
  pq.push({0, source});

  while (!pq.empty()) {
    auto [d, u] = pq.top();
    pq.pop();
    if (d > dist[u]) continue;

    auto edges = G.get_edges(u, preds);
    for (const auto& e : edges) {
      int new_dist = dist[u] + e.w;
      if (new_dist < dist[e.v]) {
        dist[e.v] = new_dist;
        pq.push({new_dist, e.v});
      }
    }
  }

  size_t reachable = 0;
  for (uintV i = 0; i < n; i++) {
    if (dist[i] < INF) reachable++;
  }

  return {std::move(dist), reachable};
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

  double total_time = 0.0;
  size_t last_reachable = 0;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto result = TemporalSSSP(source, G, preds);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_reachable = result.reachable;
    std::cout << "[temporal_sssp] round=" << r
              << " reachable=" << result.reachable
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_sssp] avg_time_s=" << (total_time / FLAGS_rounds)
            << " reachable=" << last_reachable << "\n";
  return 0;
}
