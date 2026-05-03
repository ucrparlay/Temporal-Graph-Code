// --graph_type=timestamp
#include "algorithms/static/static_common.h"
#include "algorithms/algo/bfs.h"

DEFINE_bool(temporal_bfs_use_streaming, false,
            "if true, use streaming BFS (container for_each_edge); default runs the original "
            "flatten-based TemporalBFS");

DEFINE_bool(run_static_serial_once, false,
            "if true, run ONLY the serial static BFS baseline");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[static_bfs] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_bfs] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    // PickSources uses G.num_vertices() (not SG.num_vertices()) so the
    // source set matches what temporal/interval BFS would pick on the
    // same input file.
    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    std::cout << "[static_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    auto results = RunBfsAcrossSources(
        "[static_bfs]", sources, [&](uintV src) -> size_t {
          if (FLAGS_run_static_serial_once) return StaticBFS_Serial(src, SG);
          return StaticBFS(src, SG);
        });
    ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);
    std::cout << "[static_bfs] extract_s=" << extract_time
              << " mode=" << (FLAGS_run_static_serial_once ? "serial" : "parallel")
              << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_bfs] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    std::cout << "[static_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << FLAGS_ts_start << "," << FLAGS_ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    auto results = RunBfsAcrossSources(
        "[static_bfs]", sources, [&](uintV src) -> size_t {
          if (FLAGS_run_static_serial_once) return StaticBFS_Serial(src, SG);
          if (FLAGS_temporal_bfs_use_streaming) return StaticBFS_Streaming(src, SG);
          return StaticBFS(src, SG);
        });
    ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);
    std::cout << "[static_bfs] extract_s=" << extract_time
              << " mode=" << (FLAGS_run_static_serial_once ? "serial" : "parallel")
              << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
