#include "algorithms/bench_common.h"

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS(uintV source, const GraphT& G,
                   const std::vector<PredT>& preds) {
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

    auto candidates = G.edge_map(all_edges, [&](const EdgeT& e) -> uintV {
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

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();

    std::cout << "[temporal_bfs] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_bfs] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    double total_time = 0.0;
    size_t last_reached = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      size_t reached = TemporalBFS<TGraph, TEdge, Pred>(source, G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reached = reached;
      std::cout << "[temporal_bfs] round=" << r << " reached=" << reached
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_bfs] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reached=" << last_reached << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();

    std::cout << "[temporal_bfs] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    uintV source = FLAGS_source;

    std::cout << "[temporal_bfs] source=" << source
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    double total_time = 0.0;
    size_t last_reached = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      size_t reached = TemporalBFS<IvGraph, IvEdge, IvPred>(source, G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reached = reached;
      std::cout << "[temporal_bfs] round=" << r << " reached=" << reached
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_bfs] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reached=" << last_reached << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
//./interval_bfs   --graph_type=interval   --input=../../dataset/wikipedia.iv.tsv   --format=iv_tsv   --ts_start=??   --ts_end=??   --source=0   --rounds=3   --bidirectional=true