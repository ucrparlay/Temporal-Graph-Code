
#include "algorithms/algo/bfs.h"
#include "algorithms/algo/filter.h"
#include "algorithms/test/test_kcore.h"
#include "algorithms/test/test_cc.h"
#include "baselines/kairos/load_source.h"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

DEFINE_string(graph_name, "graph",
              "Logical graph name printed in output.");


// ============================================================
// Report index size
// ============================================================

template <class Graph>
void ReportIndexSize(const Graph& G,
                     const char* graph_type,
                     const char* container_name,
                     double load_seconds) {

    const auto t0 = Clock::now();

    const size_t index_bytes = G.index_size_bytes();

    const auto t1 = Clock::now();

    constexpr double MiB = 1024.0 * 1024.0;
    constexpr double GiB = 1024.0 * 1024.0 * 1024.0;

    std::cout
        << "[graph_info]"
        << " graph_name=" << FLAGS_graph_name
        << " graph_type=" << graph_type
        << " container=" << container_name
        << " n=" << G.num_vertices()
        << " m=" << G.num_edges()
        << " load_s=" << load_seconds
        << "\n";

    std::cout
        << "[index_size]"
        << " graph_name=" << FLAGS_graph_name
        << " graph_type=" << graph_type
        << " container=" << container_name
        << " index_bytes=" << index_bytes
        << " index_mib=" << index_bytes / MiB
        << " index_gib=" << index_bytes / GiB
        << " measure_s=" << SecondsSince(t0, t1)
        << "\n";
}

// ============================================================
// Main
// ============================================================

int main(int argc, char** argv) {

    gflags::ParseCommandLineFlags(&argc, &argv, true);

    // --------------------------------------------------------
    // Timestamp graph: CSR
    // --------------------------------------------------------

    if (FLAGS_graph_type == "timestamp") {

        std::cout << "\nLoading timestamp graph (CSR)..."
                  << std::endl;

        const auto t0 = Clock::now();

        TGraph G = LoadTimestampGraph();

        const auto t1 = Clock::now();

        ReportIndexSize(
            G,
            "timestamp",
            "csr",
            SecondsSince(t0, t1)
        );

        return EXIT_SUCCESS;
    }

    // --------------------------------------------------------
    // Interval graph
    // --------------------------------------------------------

    if (FLAGS_graph_type == "interval") {

        // Interval Tree
        if (FLAGS_interval_container == "interval_tree") {

            std::cout
                << "\nLoading interval graph (Interval Tree)..."
                << std::endl;

            const auto t0 = Clock::now();

            IvGraph G = LoadIntervalGraph();

            const auto t1 = Clock::now();

            ReportIndexSize(
                G,
                "interval",
                "interval_tree",
                SecondsSince(t0, t1)
            );

            return EXIT_SUCCESS;
        }

        // CPAM
        if (FLAGS_interval_container == "cpam") {

            std::cout
                << "\nLoading interval graph (CPAM)..."
                << std::endl;

            const auto t0 = Clock::now();

            IvGraphCPAM G = LoadIntervalGraphCPAM();

            const auto t1 = Clock::now();

            ReportIndexSize(
                G,
                "interval",
                "cpam",
                SecondsSince(t0, t1)
            );

            std::cout.flush();
            std::cerr.flush();

            // Avoid potentially expensive destruction
            // of persistent CPAM checkpoints.
            std::exit(EXIT_SUCCESS);
        }

        std::cerr
            << "Error: unknown --interval_container="
            << FLAGS_interval_container
            << "\n";

        return EXIT_FAILURE;
    }

    std::cerr
        << "Error: unknown --graph_type="
        << FLAGS_graph_type
        << " (supported: timestamp, interval)\n";

    return EXIT_FAILURE;
}
