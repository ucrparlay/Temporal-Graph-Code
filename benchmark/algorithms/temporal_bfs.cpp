#include "algorithms/bench_common.h"

size_t TemporalBFS(uintV source, const TGraph& G,
                   const std::vector<Pred>& preds) {
  uintV n = G.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto edge_sets = G.vertex_map(frontier, [&](uintV u) {
      return G.get_edges(u, preds);
    });
    auto all_edges = parlay::flatten(edge_sets);

    auto candidates = G.edge_map(all_edges, [&](const TEdge& e) -> uintV {
      bool expected = false;
      if (!visited[e.v].load(std::memory_order_relaxed) &&
          visited[e.v].compare_exchange_strong(expected, true,
                                               std::memory_order_relaxed)) {
        return e.v;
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

  std::cout << "[temporal_bfs] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[temporal_bfs] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
  auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);

  std::cout << "[temporal_bfs] num_sources=" << sources.size()
            << " source_seed=" << FLAGS_source_seed
            << " top_sources=" << FLAGS_top_sources
            << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds << "\n";

  auto results = RunBfsAcrossSources(
      "[temporal_bfs]", sources,
      [&](uintV src) { return TemporalBFS(src, G, preds); });
  ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
  return 0;
}
