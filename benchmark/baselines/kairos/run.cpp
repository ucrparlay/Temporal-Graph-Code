#include "algorithms/algo/bfs.h"
#include "algorithms/algo/filter.h"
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

static std::vector<int32_t>
ParseTimestampSeq(const std::string& s) {
    std::vector<int32_t> result;

    if (s.empty()) {
        return result;
    }

    std::stringstream ss(s);
    std::string token;

    while (std::getline(ss, token, ',')) {
        if (token.empty()) {
            continue;
        }

        long long value;
        try {
            value = std::stoll(token);
        } catch (const std::exception&) {
            throw std::invalid_argument(
                "Invalid timestamp: " + token);
        }

        if (value < std::numeric_limits<int32_t>::min() ||
            value > std::numeric_limits<int32_t>::max()) {
            throw std::out_of_range(
                "Timestamp out of int32_t range: " + token);
        }

        result.push_back(static_cast<int32_t>(value));
    }

    return result;
}


static std::vector<std::pair<int32_t, int32_t>>
GetTimestampQueries() {
    const auto starts = ParseTimestampSeq(FLAGS_ts_start_seq);
    const auto ends = ParseTimestampSeq(FLAGS_ts_end_seq);

    // No sequence provided: use the original single query.
    if (starts.empty() && ends.empty()) {
        return {{
            static_cast<int32_t>(FLAGS_ts_start),
            static_cast<int32_t>(FLAGS_ts_end)
        }};
    }

    // Sequence arguments must appear together.
    if (starts.empty() || ends.empty()) {
        throw std::invalid_argument(
            "--ts_start_seq and --ts_end_seq must be specified together");
    }

    if (starts.size() != ends.size()) {
        throw std::invalid_argument(
            "--ts_start_seq and --ts_end_seq must have the same length");
    }

    std::vector<std::pair<int32_t, int32_t>> queries;
    queries.reserve(starts.size());

    for (size_t i = 0; i < starts.size(); ++i) {
        if (starts[i] > ends[i]) {
            throw std::invalid_argument(
                "Invalid timestamp window at index " +
                std::to_string(i) + ": [" +
                std::to_string(starts[i]) + "," +
                std::to_string(ends[i]) + "]");
        }

        queries.emplace_back(starts[i], ends[i]);
    }

    return queries;
}

template <class Graph>
void RunIntervalFilterBenchmark(
    const Graph& G,
    int32_t ts_start,
    int32_t ts_end) {

    auto preds =
        MakeIntervalPredicates(ts_start, ts_end);

    if (ts_start != ts_end) {
        std::cerr
            << "[filter] WARNING: this benchmark is intended for Cover(t), "
            << "but ts_start != ts_end: ["
            << ts_start << "," << ts_end << "]\n";
    }

    const size_t n =
        static_cast<size_t>(G.num_vertices());

    parlay::sequence<size_t> per_vertex_counts(n);

    std::cout
        << "[filter] graph_type=interval"
        << " n=" << G.num_vertices()
        << " m=" << G.num_edges()
        << " ts_window=[" << ts_start
        << "," << ts_end << "]"
        << " warmup=" << FLAGS_warmup_rounds
        << " rounds=" << FLAGS_rounds
        << "\n";

    for (int r = 0; r < FLAGS_warmup_rounds; ++r) {
        TemporalFilterAllEdges<Graph, IvPred>(
            G,
            preds,
            per_vertex_counts);
    }

    double total_time = 0.0;
    for (int r = 0; r < FLAGS_rounds; ++r) {
        auto t0 = Clock::now();
        TemporalFilterAllEdges<Graph, IvPred>(
            G,
            preds,
            per_vertex_counts);

        auto t1 = Clock::now();

        const double runtime =
            SecondsSince(t0, t1);

        total_time += runtime;

        std::cout
            << "[filter] round=" << r
            << " runtime_s=" << runtime
            << "\n";
    }
    const uint64_t filtered_edges =
        SumTemporalFilteredEdges(
            per_vertex_counts);

    const uint64_t original_edges =
        static_cast<uint64_t>(
            G.num_edges());

    const double selectivity =
        original_edges == 0
            ? 0.0
            : static_cast<double>(filtered_edges) /
                  static_cast<double>(original_edges);

    const double avg_runtime =
        FLAGS_rounds == 0
            ? 0.0
            : total_time /
                  static_cast<double>(FLAGS_rounds);

    std::cout
        << "[filter] filtered_edges="
        << filtered_edges
        << "\n";

    std::cout
        << "[filter] original_edges="
        << original_edges
        << "\n";

    std::cout
        << "[filter] selectivity="
        << selectivity
        << "\n";

    std::cout
        << "[filter] avg_runtime_s="
        << avg_runtime
        << "\n";
}

template <class Graph>
void RunIntervalStaticBFSBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end) {

  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);

  std::vector<uintV> sources;
  if (!FLAGS_sources_file.empty()) {
    sources = LoadSourcesFromFile(
        FLAGS_sources_file, FLAGS_num_sources);
  } else {
    sources = PickSources(
        G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed);
  }

  std::cout << "[static_bfs] num_sources=" << sources.size()
            << " source_seed=" << FLAGS_source_seed
            << " top_sources=" << FLAGS_top_sources
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds
            << " impl=ligra"
            << " graph_type=interval\n";

  StaticBFSLigraEngine engine(SG);

  auto results = RunBfsAcrossSources(
      "[static_bfs]", sources,
      [&](uintV src) -> size_t {
        return engine.bfs(src);
      });

  ReportTopKBfs("[static_bfs]", results, FLAGS_top_sources);

  std::cout << "[static_bfs] extract_s=" << extract_time
            << " impl=ligra\n";
}
template <class Graph>
void RunIntervalTemporalBFSBenchmark(const Graph& G,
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
            return TemporalBFS_LigraStyle<Graph, IvEdge, IvPred>(src, G, preds,true);
        });

    ReportTopKBfs("[temporal_bfs]", results, FLAGS_top_sources);
}
template <class Graph>
void run_benchmarks(Graph& G) {
    const auto queries = GetTimestampQueries();

    std::cout << "[queries] count="
              << queries.size()
              << "\n";

    for (size_t i = 0; i < queries.size(); ++i) {
        const auto [ts_start, ts_end] = queries[i];

        std::cout
            << "\n========== Query "
            << (i + 1)
            << "/"
            << queries.size()
            << " ts_window=["
            << ts_start
            << ","
            << ts_end
            << "] ==========\n";

        if (FLAGS_modes == "static") {
            RunIntervalStaticCCBenchmark(
                G, ts_start, ts_end);

            RunIntervalStaticKCoreHBBenchmark(
                G, ts_start, ts_end);

            RunIntervalStaticBFSBenchmark(
                G, ts_start, ts_end);

        } else if (FLAGS_modes == "temporal") {
            // RunIntervalFilterBenchmark(
            //     G, ts_start, ts_end);

            RunIntervalTemporalCCBenchmark(
                G, ts_start, ts_end);

            RunIntervalTemporalKCoreHBBenchmark(
                G, ts_start, ts_end);

            RunIntervalTemporalBFSBenchmark(
                G, ts_start, ts_end);

        } else {
            throw std::invalid_argument(
                "Unknown --modes=" + FLAGS_modes +
                " (supported: temporal, static)");
        }
    }
}
int main(int argc, char** argv) {
    gflags::ParseCommandLineFlags(&argc, &argv, true);
    std::cout << "\nLoading interval graph..." << std::endl;
    if (FLAGS_interval_container == "interval_tree") {
        std::cerr << "Running benchmarks with Interval Tree interval container...\n";
        auto t0 = Clock::now();
        IvGraph G = LoadIntervalGraph();
        auto t1 = Clock::now();
        std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                << " graph_type=interval"
                << " n=" << G.num_vertices()
                << " m=" << G.num_edges()
                << " load_s=" << SecondsSince(t0, t1) << "\n";
        run_benchmarks<IvGraph>(G);
    } else if (FLAGS_interval_container == "cpam") {
        std::cerr << "Running benchmarks with CPAM interval container...\n";
        auto t0 = Clock::now();
        IvGraphCPAM G = LoadIntervalGraphCPAM();
        auto t1 = Clock::now();
        std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                << " graph_type=interval"
                << " n=" << G.num_vertices()
                << " m=" << G.num_edges()
                << " load_s=" << SecondsSince(t0, t1) << "\n";
        run_benchmarks<IvGraphCPAM>(G);
        std::cout.flush();
        std::cerr.flush();
        std::exit(0);
    } else {
        std::cerr << "Error: unknown --interval_container="
                  << FLAGS_interval_container << "\n";
        std::exit(1);
    }
    return 0;
}