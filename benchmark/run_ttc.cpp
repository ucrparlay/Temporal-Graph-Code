#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "algorithms/algo/bfs.h"
#include "algorithms/algo/filter.h"
#include "algorithms/bench_common.h"
#include "algorithms/test/test_ttc.h"

DEFINE_string(graph_name, "graph", "Logical graph name for logs.");
DEFINE_string(ttc_query_file, "", "One non-negative TTC delta per line.");
DEFINE_string(ttc_output_prefix, "",
              "Optional prefix for M1..M8 output files (<prefix>_0.txt, ...).");
DEFINE_string(ttc_ettc_prefix, "",
              "Optional prefix of ETTC results for the same delta queries.");
DEFINE_bool(ttc_check, false,
            "Run independent brute-force correctness check (small graphs only).");

int main(int argc, char* argv[]) {
    gflags::ParseCommandLineFlags(&argc, &argv, true);

    try {
        if (FLAGS_graph_type != "timestamp") {
            throw std::runtime_error("TTC requires --graph_type=timestamp");
        }

        if (FLAGS_bidirectional) {
            throw std::runtime_error(
                "ETTC-compatible TTC requires --bidirectional=false");
        }

        if (FLAGS_ttc_query_file.empty()) {
            throw std::runtime_error("Please specify --ttc_query_file");
        }

        const auto deltas =
            LoadTemporalTriangleQueries(FLAGS_ttc_query_file);

        std::cout << std::fixed << std::setprecision(9);

        const auto load_start = std::chrono::steady_clock::now();

        auto G = LoadTimestampGraph();

        const double load_s = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - load_start).count();

        std::cout << "[temporal_ttc_graph]"
                  << " name=" << FLAGS_graph_name
                  << " graph_type=timestamp"
                  << " n=" << G.num_vertices()
                  << " m=" << G.num_edges()
                  << " bidirectional=false"
                  << " load_s=" << load_s
                  << " query_file=" << FLAGS_ttc_query_file
                  << std::endl;

        if (FLAGS_ttc_check) {
            CheckTemporalTriangleCountingAgainstReference(G, deltas);
        }

        const auto results =
            RunTimestampTemporalTriangleCountingBenchmark(
                G, deltas, FLAGS_ttc_output_prefix);

        if (!FLAGS_ttc_ettc_prefix.empty()) {
            CheckTemporalTriangleCountingAgainstETTC(
                results, deltas, FLAGS_ttc_ettc_prefix);
        }

        return EXIT_SUCCESS;

    } catch (const std::exception& e) {
        std::cerr << "[temporal_ttc] ERROR: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
