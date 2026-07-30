#include "algorithms/algo/bfs.h"
#include "algorithms/test/test_kcore.h"
#include "algorithms/test/test_cc.h"
#include "baselines/kairos/load_source.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

DEFINE_string(
    graph_name,
    "graph",
    "Logical name printed in section markers; defaults to 'graph'.");

DEFINE_string(
    sources_file,
    "",
    "Optional file containing BFS source vertex IDs, one per line. "
    "If set, overrides random source selection.");

DEFINE_string(
    modes,
    "temporal",
    "Comma-separated list of modes to run "
    "(supported: temporal, static).");

void RunTimestampStaticBFSBenchmark(
    const TGraph& G,
    int32_t ts_start,
    int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);

  auto [extracted_graph, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(extracted_graph);

  EmitQueryInfo(SG);

  std::vector<uintV> sources;
  if (!FLAGS_sources_file.empty()) {
    sources =
        LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
  } else {
    sources = PickSources(
        G.num_vertices(),
        FLAGS_num_sources,
        FLAGS_source_seed);
  }

  std::cout << "[static_bfs]"
            << " num_sources=" << sources.size()
            << " source_seed=" << FLAGS_source_seed
            << " sources_file=" << FLAGS_sources_file
            << " top_sources=" << FLAGS_top_sources
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp"
            << "\n";

  auto results = RunBfsAcrossSources(
      "[static_bfs]",
      sources,
      [&](uintV src) -> size_t {
        return StaticBFS(src, SG);
      });

  ReportTopKBfs(
      "[static_bfs]",
      results,
      FLAGS_top_sources);

  std::cout << "[static_bfs]"
            << " extract_s=" << extract_time
            << "\n";
}

void RunTimestampTemporalBFSBenchmark(
    const TGraph& G,
    int32_t ts_start,
    int32_t ts_end) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);

  std::vector<uintV> sources;
  if (!FLAGS_sources_file.empty()) {
    sources =
        LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
  } else {
    sources = PickSources(
        G.num_vertices(),
        FLAGS_num_sources,
        FLAGS_source_seed);
  }

  std::cout << "[temporal_bfs]"
            << " num_sources=" << sources.size()
            << " source_seed=" << FLAGS_source_seed
            << " sources_file=" << FLAGS_sources_file
            << " top_sources=" << FLAGS_top_sources
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp"
            << "\n";

  auto results = RunBfsAcrossSources(
      "[temporal_bfs]",
      sources,
      [&](uintV src) -> size_t {
        return TemporalBFS<TGraph, TEdge, Pred>(
            src,
            G,
            preds);
      });

  ReportTopKBfs(
      "[temporal_bfs]",
      results,
      FLAGS_top_sources);
}

static bool ModeEnabled(
    const std::string& modes,
    const std::string& target) {
  std::stringstream ss(modes);
  std::string mode;

  while (std::getline(ss, mode, ',')) {
    const size_t first = mode.find_first_not_of(" \t");
    if (first == std::string::npos) {
      continue;
    }

    const size_t last = mode.find_last_not_of(" \t");
    mode = mode.substr(first, last - first + 1);

    if (mode == target) {
      return true;
    }
  }

  return false;
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "\nLoading timestamp graph..." << std::endl;

  auto t0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t1 = Clock::now();

  std::cout << "[graph_info]"
            << " graph_name=" << FLAGS_graph_name
            << " graph_type=timestamp"
            << " n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t0, t1)
            << "\n";

  const bool run_static =
      ModeEnabled(FLAGS_modes, "static");
  const bool run_temporal =
      ModeEnabled(FLAGS_modes, "temporal");

  if (!run_static && !run_temporal) {
    std::cerr
        << "error: --modes must contain at least one supported mode: "
        << "static or temporal\n";
    return 2;
  }

  if (run_static) {
    RunTimestampStaticCCBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);

    RunTimestampStaticKCoreHBBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);

    RunTimestampStaticBFSBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);
  }

  if (run_temporal) {
    RunTimestampTemporalCCBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);

    RunTimestampTemporalKCoreHBBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);

    RunTimestampTemporalBFSBenchmark(
        G,
        FLAGS_ts_start,
        FLAGS_ts_end);
  }

  return 0;
}