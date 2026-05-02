// --graph_type=timestamp
#include "algorithms/static/static_common.h"
#include "algorithms/algo/bfs_core.h"

DEFINE_bool(temporal_bfs_use_streaming, false,
            "if true, use streaming BFS (container for_each_edge); default runs the original "
            "flatten-based TemporalBFS");

DEFINE_bool(run_static_serial_once, false,
            "if true, run ONLY the serial static BFS baseline");

size_t StaticBFS(uintV source, const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            bool expected = false;
            if (!visited[v].load(std::memory_order_relaxed) &&
                visited[v].compare_exchange_strong(expected, true,
                                                   std::memory_order_relaxed)) {
              return v;
            }
            return kNoVertex;
          });
        }));

    frontier = parlay::filter(next_candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

// Static BFS on CSR snapshot (outgoing adjacency).
template <class CSR>
size_t StaticBFS_Streaming(uintV source, const CSR& csr) {

  auto enum_neighbors = [&](uintV u, auto&& visit) {
    size_t l = (size_t)csr.offsets[u];
    size_t r = (size_t)csr.offsets[u + 1];
    for (size_t i = l; i < r; i++) visit(csr.edges[i]);
  };

  return BFSCore(source, csr.n, enum_neighbors);
}


static size_t StaticBFS_Serial(uintV source, const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (source >= n) return 0;

  std::vector<uint8_t> visited(n, 0);
  visited[source] = 1;

  std::vector<uintV> frontier;
  std::vector<uintV> next;
  frontier.reserve(1024);
  next.reserve(1024);

  frontier.push_back(source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    next.clear();

    for (uintV u : frontier) {
      const size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);

      for (size_t i = 0; i < deg; ++i) {
        const uintV v = nbrs[i];
        if (!visited[v]) {
          visited[v] = 1;
          next.push_back(v);
          ++visited_cnt;
        }
      }
    }

    frontier.swap(next);
  }

  return visited_cnt;
}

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
