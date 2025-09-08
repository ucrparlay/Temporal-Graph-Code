#include <iostream>
#include <string>

#include "include/graph.h"
#include "include/temporal_edge.h"
#include "include/temporal_graph.h"
#include "parlay/io.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

int main(int argc, char* argv[]) {
  if (argc < 3) {
    cout << "Usage: " << argv[0]
         << " <input_graph> <output_temporal_graph> [max_timestamp] [seed]"
         << endl;
    cout << "  input_graph: Input plain graph file (.adj or .bin format)"
         << endl;
    cout << "  output_temporal_graph: Output temporal graph file (.adj format "
            "with timestamps)"
         << endl;
    cout << "  max_timestamp: Maximum timestamp value (default: 10000)" << endl;
    cout << "  seed: Random seed for reproducibility (default: 0)" << endl;
    return 1;
  }

  string input_file = argv[1];
  string output_file = argv[2];
  uintT max_timestamp = 10000;
  int seed = 0;

  if (argc >= 4) {
    max_timestamp = stoul(argv[3]);
  }
  if (argc >= 5) {
    seed = stoi(argv[4]);
  }

  try {
    // Load plain graph
    cout << "Loading plain graph from: " << input_file << endl;
    Graph<> graph;
    graph.read_graph(input_file.c_str());

    cout << "Graph loaded: " << graph.n << " vertices, " << graph.m << " edges"
         << endl;
    cout << "Converting to temporal graph with timestamps in range [0, "
         << max_timestamp << "]" << endl;
    cout << "Using seed: " << seed << endl;

    // Convert to temporal graph
    auto temporal_edges = convert_to_temporal_graph(graph, max_timestamp, seed);

    // Save temporal graph
    save_temporal_graph(graph, output_file, max_timestamp, seed);

    cout << "Conversion completed successfully!" << endl;
    cout << "Temporal graph saved to: " << output_file << endl;

    // Show some statistics
    cout << "\nTemporal edge statistics:" << endl;
    cout << "Total edges: " << temporal_edges.size() << endl;

    // Find timestamp range
    uintT min_time = temporal_edges[0].temporal_info;
    uintT max_time = temporal_edges[0].temporal_info;

    for (const auto& edge : temporal_edges) {
      min_time = min(min_time, edge.temporal_info);
      max_time = max(max_time, edge.temporal_info);
    }

    cout << "Timestamp range: [" << min_time << ", " << max_time << "]" << endl;

    // Count edges by timestamp (sample first 10 timestamps)
    sequence<uintT> timestamps = tabulate(temporal_edges.size(), [&](size_t i) {
      return temporal_edges[i].temporal_info;
    });

    sort_inplace(timestamps);
    cout << "First 10 timestamps: ";
    for (size_t i = 0; i < min(10UL, timestamps.size()); i++) {
      cout << timestamps[i] << " ";
    }
    cout << endl;

  } catch (const exception& e) {
    cerr << "Error: " << e.what() << endl;
    return 1;
  }

  return 0;
}
