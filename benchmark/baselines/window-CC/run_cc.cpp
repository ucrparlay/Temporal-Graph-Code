#include "algorithms/algo/bfs.h"
#include "algorithms/test/test_kcore.h"
#include "algorithms/test/test_cc.h"
#include "baselines/kairos/load_source.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <utility>
#include <string>
#include <iostream>

DEFINE_string(graph_name, "graph",
              "logical name printed in section markers; defaults to 'graph'");

DEFINE_string(sources_file, "",
              "Optional file containing BFS source vertex ids, one per line. "
              "If set, overrides random source selection.");

DEFINE_string(modes, "temporal",
              "comma-separated list of modes to run "
              "(supported: temporal, static)");

DEFINE_string(query_file, "",
              "Optional file containing timestamp window queries: ts_start ts_end per line. "
              "If set, overrides --ts_start and --ts_end.");

static std::vector<std::pair<int64_t, int64_t>>
LoadQueryFile(const std::string& filename) {
    std::ifstream fin(filename);
    if (!fin) {
        throw std::runtime_error("Cannot open query file: " + filename);
    }

    std::vector<std::pair<int64_t, int64_t>> queries;
    std::string line;

    while (std::getline(fin, line)) {
        if (line.empty()) continue;
        if (line[0] == '#' || line[0] == '%') continue;

        std::istringstream iss(line);
        int64_t ts, te;
        if (!(iss >> ts >> te)) continue;

        queries.emplace_back(ts, te);
    }

    if (queries.empty()) {
        throw std::runtime_error("Empty query file: " + filename);
    }

    return queries;
}

static bool HasMode(const std::string& modes, const std::string& target) {
    return modes.find(target) != std::string::npos;
}

int main(int argc, char** argv) {
    gflags::ParseCommandLineFlags(&argc, &argv, true);

    std::cout << "\nLoading timestamp graph..." << std::endl;

    auto t0 = Clock::now();
    TGraph G = LoadTimestampGraph();
    auto t1 = Clock::now();
   // while(1);

    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=timestamp"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1) << "\n";

    std::vector<std::pair<int64_t, int64_t>> queries;

    if (!FLAGS_query_file.empty()) {
        queries = LoadQueryFile(FLAGS_query_file);
    } else {
        queries.emplace_back(FLAGS_ts_start, FLAGS_ts_end);
    }

    std::cout << "[query_info] num_queries=" << queries.size()
              << " query_file=" << FLAGS_query_file << "\n";

    auto q_all_start = Clock::now();

    for (size_t qi = 0; qi < queries.size(); qi++) {
        auto [ts_start, ts_end] = queries[qi];

        std::cout << "\n[query_begin] qid=" << qi
                  << " ts_start=" << ts_start
                  << " ts_end=" << ts_end << "\n";

        auto q_start = Clock::now();

        if (HasMode(FLAGS_modes, "static")) {
            RunTimestampStaticCCBenchmark(G, ts_start, ts_end);
        }

        if (HasMode(FLAGS_modes, "temporal")) {
            RunTimestampTemporalCCBenchmark(G, ts_start, ts_end);
        }

        auto q_end = Clock::now();

        std::cout << "[query_end] qid=" << qi
                  << " wall_s=" << SecondsSince(q_start, q_end)
                  << "\n";
    }

    auto q_all_end = Clock::now();

    double total_s = SecondsSince(q_all_start, q_all_end);
    double avg_s = total_s / static_cast<double>(queries.size());

    std::cout << "\n[query_summary]"
              << " graph_name=" << FLAGS_graph_name
              << " num_queries=" << queries.size()
              << " total_wall_s=" << total_s
              << " avg_wall_s=" << avg_s
              << "\n";

    return 0;
}