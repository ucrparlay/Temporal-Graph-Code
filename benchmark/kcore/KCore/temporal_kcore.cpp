#include "temporal_kcore.h"

#include <iostream>
#include <string>
#include <vector>

#include "include/temporal_edge.h"
#include "include/temporal_graph.h"
#include "parlay/internal/get_time.h"
#include "parlay/io.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

// Simple command line argument parser
struct Args {
  string input_file;
  uintT start_time = 0;
  uintT end_time = 1000;
  bool help = false;
};

Args parse_args(int argc, char* argv[]) {
  Args args;

  for (int i = 1; i < argc; i++) {
    string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      args.help = true;
    } else if (arg == "-f" || arg == "--file") {
      if (i + 1 < argc) {
        args.input_file = argv[++i];
      }
    } else if (arg == "-s" || arg == "--start") {
      if (i + 1 < argc) {
        args.start_time = stoul(argv[++i]);
      }
    } else if (arg == "-e" || arg == "--end") {
      if (i + 1 < argc) {
        args.end_time = stoul(argv[++i]);
      }
    }
  }

  return args;
}

void print_help() {
  cout << "Temporal K-Core Algorithm\n";
  cout << "Usage: temporal_kcore [options]\n";
  cout << "Options:\n";
  cout << "  -f, --file <file>     Input temporal graph file (required)\n";
  cout << "  -s, --start <time>    Start time for temporal window (default: "
          "0)\n";
  cout << "  -e, --end <time>      End time for temporal window (default: "
          "1000)\n";
  cout << "  -h, --help            Show this help message\n";
}

int main(int argc, char* argv[]) {
  Args args = parse_args(argc, argv);

  if (args.help || args.input_file.empty()) {
    print_help();
    return 0;
  }

  try {
    // Load temporal graph
    cout << "Loading temporal graph from: " << args.input_file << endl;
    TemporalTimestampGraph<int> graph(args.input_file);

    cout << "Graph loaded: " << graph.num_vertices() << " vertices, "
         << graph.num_edges() << " edges" << endl;

    // Create time window
    auto time_window = make_pair(args.start_time, args.end_time);
    cout << "Time window: [" << time_window.first << ", " << time_window.second
         << "]" << endl;

    // Create temporal k-core solver
    TemporalKCore<TemporalTimestampGraph<int>> solver(graph, time_window);

    // Compute temporal k-core
    cout << "Computing temporal k-core..." << endl;
    parlay::internal::timer t;
    t.start();

    auto coreness = solver.compute_temporal_kcore();

    t.stop();
    cout << "Computation completed in " << t.total_time() << " seconds" << endl;

    // Analyze results
    size_t n = graph.num_vertices();
    size_t max_core = reduce(coreness, maxm<uintV>());
    size_t min_core = reduce(coreness, minm<uintV>());

    // Count vertices by core number
    sequence<size_t> core_counts(max_core + 1, 0);
    parallel_for(0, n,
                 [&](size_t i) { write_add(&core_counts[coreness[i]], 1); });

    cout << "\nResults:\n";
    cout << "Max core number: " << max_core << endl;
    cout << "Min core number: " << min_core << endl;
    cout << "\nCore distribution:\n";
    for (size_t k = 0; k <= max_core; k++) {
      if (core_counts[k] > 0) {
        cout << "k=" << k << ": " << core_counts[k] << " vertices" << endl;
      }
    }

    // Find vertices in the highest core
    cout << "\nVertices in highest core (k=" << max_core << "): ";
    size_t count = 0;
    for (size_t i = 0; i < n && count < 10; i++) {
      if (coreness[i] == max_core) {
        cout << i << " ";
        count++;
      }
    }
    if (count == 10) cout << "...";
    cout << endl;

  } catch (const exception& e) {
    cerr << "Error: " << e.what() << endl;
    return 1;
  }

  return 0;
}
