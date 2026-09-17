#pragma once
#include <optional>

#include "algorithms/algo/bfs.h"
DEFINE_bool(temporal_bfs_use_streaming, false,
        "if true, use streaming hybrid BFS (small-degree brute scan, "
        "large-degree container for_each_edge); default runs the original "
        "flatten-based TemporalBFS");

DEFINE_int64(temporal_bfs_degree_threshold, 256,
         "degree threshold for streaming hybrid BFS: brute scan when "
         "outdegree<=thr, otherwise use for_each_edge; set <0 to always "
         "use for_each_edge");


DEFINE_bool(run_static_serial_once, false,
            "if true, run ONLY the serial static BFS baseline");

DEFINE_string(static_bfs_impl, "diropt",
              "static BFS implementation: 'diropt' = direction-optimizing "
              "(top-down/bottom-up, PASGAL-style heuristic); 'pasgal' = full "
              "PASGAL engine (hashbags, sampled size estimation, local "
              "queues); 'simple' = original parallel push BFS. Reached "
              "counts are identical.");

// Pick the parallel static BFS variant (serial/streaming handled separately).
// The 'pasgal' impl is stateful (engine constructed once per window, outside
// the timed rounds) and is dispatched via MakeStaticBFSRunner below.
inline size_t RunStaticBFSImpl(uintV src, const StaticGraph& SG) {
  if (FLAGS_static_bfs_impl == "simple") return StaticBFS_Simple(src, SG);
  return StaticBFS(src, SG);
}

// Build the per-window static BFS runner. For 'pasgal' this allocates the
// engine's bags/dist/frontier once here (outside the timed rounds, matching
// PASGAL's own harness); every other impl stays a plain stateless call.
inline auto MakeStaticBFSRunner(const StaticGraph& SG) {
  auto engine = std::make_shared<std::optional<StaticBFSPasgalEngine>>();
  if (!FLAGS_run_static_serial_once && FLAGS_static_bfs_impl == "pasgal") {
    engine->emplace(SG);
  }
  return [&SG, engine](uintV src) -> size_t {
    if (FLAGS_run_static_serial_once) return StaticBFS_Serial(src, SG);
    if (engine->has_value()) return (*engine)->bfs(src);
    return RunStaticBFSImpl(src, SG);
  };
}
        
void RunTimestampTemporalBFSBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {

    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);

    std::cout << "[temporal_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming? "stream_hybrid" : "flatten")
              << "\n";

    auto results = RunBfsAcrossSources(
        "[temporal_bfs]", sources, [&](uintV src) -> size_t {
          if (FLAGS_temporal_bfs_use_streaming) {
            return TemporalBFS_StreamingHybrid<TGraph, TEdge, Pred>(
                src, G, preds, FLAGS_temporal_bfs_degree_threshold);
          }
          return TemporalBFS<TGraph, TEdge, Pred>(src, G, preds);
        });
    ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);

}
template <class Graph>
void RunIntervalTemporalBFSBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {

    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);

    std::cout << "[temporal_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming ? "stream_hybrid" : "flatten")
              << "\n";

        auto results = RunBfsAcrossSources(
            "[temporal_bfs]", sources, [&](uintV src) -> size_t {
            if (FLAGS_temporal_bfs_use_streaming) {
                return TemporalBFS_StreamingHybrid<Graph, IvEdge, IvPred>(
                    src, G, preds, FLAGS_temporal_bfs_degree_threshold);
            }
            return TemporalBFS<Graph, IvEdge, IvPred>(src, G, preds);
            });
        ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
    }

void RunTimestampStaticBFSBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    // PickSources uses G.num_vertices() (not SG.num_vertices()) so the
    // source set matches what temporal/interval BFS would pick on the
    // same input file.
    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    std::cout << "[static_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " impl=" << (FLAGS_run_static_serial_once ? "serial"
                                                           : FLAGS_static_bfs_impl)
              << " graph_type=timestamp\n";

    auto results = RunBfsAcrossSources(
        "[static_bfs]", sources, MakeStaticBFSRunner(SG));
    ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);
    std::cout << "[static_bfs] extract_s=" << extract_time
              << " mode=" << (FLAGS_run_static_serial_once ? "serial" : "parallel")
              << "\n";
}
template <class Graph>
void RunIntervalStaticBFSBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    auto sources = PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
    std::cout << "[static_bfs] num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " top_sources=" << FLAGS_top_sources
              << " ts_window=[" << ts_start << "," << ts_end << "]"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " impl=" << (FLAGS_run_static_serial_once ? "serial"
                                                           : FLAGS_static_bfs_impl)
              << " graph_type=interval\n";

    auto base_runner = MakeStaticBFSRunner(SG);
    auto results = RunBfsAcrossSources(
        "[static_bfs]", sources, [&](uintV src) -> size_t {
          if (!FLAGS_run_static_serial_once && FLAGS_temporal_bfs_use_streaming)
            return StaticBFS_Streaming(src, SG);
          return base_runner(src);
        });
    ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);
    std::cout << "[static_bfs] extract_s=" << extract_time
              << " mode=" << (FLAGS_run_static_serial_once ? "serial" : "parallel")
              << "\n";
}