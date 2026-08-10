#include "algorithms/algo/bfs.h"
#include "algorithms/test/test_kcore.h"
#include "algorithms/test/test_cc.h"
#include "baselines/kairos/load_source.h"
#include <fstream>
#include <sstream>
#include <stdexcept>
DEFINE_string(graph_name, "graph",
              "logical name printed in section markers; defaults to 'graph'");
DEFINE_string(sources_file, "",
              "Optional file containing BFS source vertex ids, one per line. "
              "If set, overrides random source selection.");
DEFINE_string(modes, "temporal",
              "comma-separated list of modes to run "
              "(supported: temporal, static)");
void RunIntervalStaticBFSBenchmark(const IvGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::vector<uintV> sources;
    if (!FLAGS_sources_file.empty()) {
        sources = LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
    } else {
        sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    }
    std::cout << "[static_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    auto results = RunBfsAcrossSources(
        "[static_bfs]", sources, [&](uintV src) -> size_t {
          return StaticBFS(src, SG);
        });
    ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);
    std::cout << "[static_bfs] extract_s=" << extract_time
              << "\n";
}
void RunIntervalTemporalBFSBenchmark(const IvGraph& G,
                                     int32_t ts_start,
                                     int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::vector<uintV> sources;
    if (!FLAGS_sources_file.empty()) {
        sources = LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
    } else {
        sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    }

    std::cout << "[temporal_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " sources_file=" << FLAGS_sources_file
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval"
              << "\n";

    auto results = RunBfsAcrossSources(
        "[temporal_bfs]", sources, [&](uintV src) -> size_t {
            //return TemporalBFS_StreamingHybrid<IvGraph, IvEdge, IvPred>(src, G, preds, 128);
         //  return TemporalBFS_old<IvGraph, IvEdge, IvPred>(src, G, preds);
            return TemporalBFS_LigraStyle<IvGraph, IvEdge, IvPred>(src, G, preds,false);
        });

    ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
}
int main(int argc, char** argv) {
    gflags::ParseCommandLineFlags(&argc, &argv, true);
    std::cout << "\nLoading interval graph..." << std::endl;
    auto t0 = Clock::now();
    IvGraph G = LoadIntervalGraph();
    auto t1 = Clock::now();
    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=interval"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1) << "\n";
    if (FLAGS_modes == "static") {
        RunIntervalStaticCCBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
        RunIntervalStaticKCoreHBBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
        RunIntervalStaticBFSBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
    }
        RunIntervalTemporalCCBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
        RunIntervalTemporalKCoreHBBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
        RunIntervalTemporalBFSBenchmark(G,FLAGS_ts_start,FLAGS_ts_end);
    return 0;
}