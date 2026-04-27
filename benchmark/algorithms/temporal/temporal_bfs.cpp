#include "algorithms/algo/bfs.h"

DEFINE_bool(temporal_bfs_use_streaming_hybrid, false,
            "if true, use streaming hybrid BFS (small-degree brute scan, "
            "large-degree container for_each_edge); default runs the original "
            "flatten-based TemporalBFS");

DEFINE_int64(temporal_bfs_degree_threshold, 256,
             "degree threshold for streaming hybrid BFS: brute scan when "
             "outdegree<=thr, otherwise use for_each_edge; set <0 to always "
             "use for_each_edge");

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