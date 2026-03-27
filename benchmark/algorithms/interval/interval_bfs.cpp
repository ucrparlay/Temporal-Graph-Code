#include "algorithms/bench_common.h"


DEFINE_bool(temporal_bfs_use_streaming_hybrid, false,
            "if true, use streaming hybrid BFS (small-degree brute scan, "
            "large-degree container for_each_edge); default runs the original "
            "flatten-based TemporalBFS");

DEFINE_int64(temporal_bfs_degree_threshold, 256,
             "degree threshold for streaming hybrid BFS: brute scan when "
             "outdegree<=thr, otherwise use for_each_edge; set <0 to always "
             "use for_each_edge");

// ------------------------------------------------------------
// Streaming BFS core 
// ------------------------------------------------------------
template <typename NeighborEnum>
size_t BFSCore_Streaming(uintV source, uintV n, NeighborEnum enum_neighbors) {
  if (source >= n) return 0;

  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  const size_t P = (size_t)parlay::num_workers();

  while (!frontier.empty()) {
    parlay::sequence<parlay::sequence<uintV>> local(P);

    parlay::parallel_for(0, frontier.size(), [&](size_t i) {
      uintV u = frontier[i];
      size_t tid = (size_t)parlay::worker_id();
      auto& buf = local[tid];

      auto try_emit = [&](uintV v) {
        bool expected = false;
        if (!visited[v].load(std::memory_order_relaxed) &&
            visited[v].compare_exchange_strong(expected, true,
                                               std::memory_order_relaxed)) {
          buf.push_back(v);
        }
      };

      enum_neighbors(u, try_emit);
    });

    size_t total = 0;
    for (size_t t = 0; t < P; t++) total += local[t].size();

    VertexSet next = VertexSet::uninitialized(total);

    parlay::sequence<size_t> offs(P + 1);
    offs[0] = 0;
    for (size_t t = 0; t < P; t++) offs[t + 1] = offs[t] + local[t].size();

    parlay::parallel_for(0, P, [&](size_t t) {
      size_t w = offs[t];
      auto& buf = local[t];
      for (size_t j = 0; j < buf.size(); j++) next[w + j] = buf[j];
    });

    frontier = std::move(next);
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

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

  return BFSCore_Streaming(source, n, enum_neighbors);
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
              << " graph_type=timestamp"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming_hybrid ? "stream_hybrid" : "flatten")
              << "\n";

    double total_time = 0.0;
    size_t last_reached = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();

      size_t reached = 0;
      if (FLAGS_temporal_bfs_use_streaming_hybrid) {
        reached = TemporalBFS_StreamingHybrid<TGraph, TEdge, Pred>(
            source, G, preds, FLAGS_temporal_bfs_degree_threshold);
      } else {
        reached = TemporalBFS<TGraph, TEdge, Pred>(source, G, preds);
      }

      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reached = reached;

      std::cout << "[temporal_bfs] round=" << r
                << " reached=" << reached
                << " time_s=" << elapsed
                << "\n";
    }

    std::cout << "[temporal_bfs] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reached=" << last_reached
              << "\n";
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
              << " graph_type=interval"
              << " mode=" << (FLAGS_temporal_bfs_use_streaming_hybrid ? "stream_hybrid" : "flatten")
              << "\n";

    double total_time = 0.0;
    size_t last_reached = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();

      size_t reached = 0;
      if (FLAGS_temporal_bfs_use_streaming_hybrid) {
        reached = TemporalBFS_StreamingHybrid<IvGraph, IvEdge, IvPred>(
            source, G, preds, FLAGS_temporal_bfs_degree_threshold);
      } else {
        reached = TemporalBFS<IvGraph, IvEdge, IvPred>(source, G, preds);
      }

      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reached = reached;

      std::cout << "[temporal_bfs] round=" << r
                << " reached=" << reached
                << " time_s=" << elapsed
                << "\n";
    }

    std::cout << "[temporal_bfs] avg_time_s=" << (total_time / FLAGS_rounds)
              << " reached=" << last_reached
              << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}

// Example:
// ./interval_bfs --graph_type=interval --input=... --format=... --ts_start=... --ts_end=... --source=171 --rounds=3 --bidirectional=true