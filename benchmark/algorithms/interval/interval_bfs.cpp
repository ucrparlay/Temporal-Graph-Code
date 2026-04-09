#include "algorithms/bench_common.h"
#include "../../bfs/bfs_core.h"


DEFINE_bool(temporal_bfs_use_streaming_hybrid, false,
            "if true, use streaming hybrid BFS (small-degree brute scan, "
            "large-degree container for_each_edge); default runs the original "
            "flatten-based TemporalBFS");

DEFINE_int64(temporal_bfs_degree_threshold, 256,
             "degree threshold for streaming hybrid BFS: brute scan when "
             "outdegree<=thr, otherwise use for_each_edge; set <0 to always "
             "use for_each_edge");

// ------------------------------------------------------------
// Original baseline 
// ------------------------------------------------------------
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

// ------------------------------------------------------------
// Optimized baseline (default OFF): streaming hybrid
// - small outdegree: scan get_edges_ref(u) + MatchAllPredicates
// - large outdegree: for_each_edge(u, preds, ...) (interval tree can accelerate)
// ------------------------------------------------------------
template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS_StreamingHybrid(uintV source, const GraphT& G,
                                  const std::vector<PredT>& preds,
                                  int64_t degree_threshold_flag) {
  const uintV n = G.num_vertices();
  if (source >= n) return 0;

  const bool always_use_foreach = (degree_threshold_flag < 0);
  const size_t thr = always_use_foreach ? 0 : (size_t)degree_threshold_flag;

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);

    if (!always_use_foreach && all.size() <= thr) {
      // brute scan + predicate check (no allocations)
      for (const auto& e : all) {
        if (MatchAllPredicates(preds, e)) emit(e.v);
      }
    } else {
      // container streaming path
      G.for_each_edge(u, preds, [&](const EdgeT& e) { emit(e.v); });
    }
  };

  return BFSCore(source, n, enum_neighbors);
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_bfs] Loading graph..."<<std::endl;
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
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
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming_hybrid ? "stream_hybrid" : "flatten")
              << "\n";

    auto results = RunBfsAcrossSources(
        "[temporal_bfs]", sources, [&](uintV src) -> size_t {
          if (FLAGS_temporal_bfs_use_streaming_hybrid) {
            return TemporalBFS_StreamingHybrid<TGraph, TEdge, Pred>(
                src, G, preds, FLAGS_temporal_bfs_degree_threshold);
          }
          return TemporalBFS<TGraph, TEdge, Pred>(src, G, preds);
        });
    ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();

    std::cout << "[temporal_bfs] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);

    std::cout << "[temporal_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming_hybrid ? "stream_hybrid" : "flatten")
              << "\n";

    auto results = RunBfsAcrossSources(
        "[temporal_bfs]", sources, [&](uintV src) -> size_t {
          if (FLAGS_temporal_bfs_use_streaming_hybrid) {
            return TemporalBFS_StreamingHybrid<IvGraph, IvEdge, IvPred>(
                src, G, preds, FLAGS_temporal_bfs_degree_threshold);
          }
          return TemporalBFS<IvGraph, IvEdge, IvPred>(src, G, preds);
        });
    ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}

// Example:
// ./interval_bfs --graph_type=interval --input=... --format=... --ts_start=... --ts_end=... --source=171 --rounds=3 --bidirectional=true