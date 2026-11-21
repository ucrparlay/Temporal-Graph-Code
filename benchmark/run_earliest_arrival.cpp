// Standalone single-source timestamp Earliest Arrival benchmark.
// Edges (u, v, t) are instantaneous; waiting is allowed, including t == arrival[u].
// Each selected source is evaluated once per measured round, with one fixed
// departure time. This is NOT window/snapshot BFS.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "algorithms/algo/bfs.h"
#include "algorithms/algo/filter.h"
#include "algorithms/bench_common.h"

DEFINE_string(graph_name, "graph", "Logical graph name printed in benchmark output.");
DEFINE_string(sources_file, "", "Optional source vertex file (one ID per line).");
DEFINE_bool(ea_check, false, "Check selected sources against a serial reference.");
DEFINE_int32(ea_check_sources, 2, "Number of sources to verify (0 = all).");
DEFINE_int64(ea_start_time, 0,
             "Fixed EA departure time; 0 includes all nonnegative timestamps.");

// Include once: test_earliest_arrival.h owns load_source.h, which lacks a guard.
#include "algorithms/test/test_earliest_arrival.h"

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);
  try {
    std::cout << "[temporal_ea] loading timestamp CSR graph...\n";
    const auto load_begin = Clock::now();
    TGraph G = LoadTimestampGraph();
    const auto load_end = Clock::now();
    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=timestamp container=csr"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(load_begin, load_end)
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << '\n';

    if (FLAGS_bidirectional) {
      std::cerr << "[temporal_ea] WARNING: reverse edges change directed "
                   "temporal reachability.\n";
    }

    const std::vector<uintV> sources = SelectEarliestArrivalSources(G);
    if (sources.empty()) {
      throw std::invalid_argument("No Earliest Arrival sources selected");
    }
    for (uintV src : sources) {
      if (src >= G.num_vertices()) {
        throw std::out_of_range("Invalid source vertex: " + std::to_string(src));
      }
    }

    const int64_t start_time = static_cast<int64_t>(FLAGS_ea_start_time);
    if (FLAGS_ea_check) {
      auto check_sources = sources;
      if (FLAGS_ea_check_sources > 0 &&
          check_sources.size() > static_cast<size_t>(FLAGS_ea_check_sources)) {
        check_sources.resize(static_cast<size_t>(FLAGS_ea_check_sources));
      }
      CheckEarliestArrivalAgainstReference(G, check_sources, start_time);
      std::cout << "[temporal_ea] reference_check=passed sources="
                << check_sources.size() << " start_time=" << start_time << '\n';
    }

    RunTimestampTemporalEarliestArrivalBenchmark(G, sources, start_time);
    return EXIT_SUCCESS;
  } catch (const std::exception& e) {
    std::cerr << "[temporal_ea] ERROR: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
