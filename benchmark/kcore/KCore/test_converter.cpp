#include <algorithm>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "graph.h"
#include "temporal_edge.h"

using namespace std;

// Function to analyze temporal graph statistics
template <class Graph>
void analyze_temporal_graph(const Graph& G, const string& filename) {
  cout << "\n=== Temporal Graph Analysis: " << filename << " ===" << endl;

  // Read the temporal graph
  auto temporal_edges = read_temporal_graph_from_pbbs(G, filename);

  cout << "Total edges: " << temporal_edges.size() << endl;
  cout << "Vertices: " << G.n << endl;

  if (temporal_edges.empty()) {
    cout << "No temporal edges found!" << endl;
    return;
  }

  // Collect timestamp statistics
  vector<uintT> timestamps;
  timestamps.reserve(temporal_edges.size());

  for (const auto& edge : temporal_edges) {
    timestamps.push_back(edge.temporal_info);
  }

  // Sort timestamps for analysis
  parlay::sort_inplace(timestamps);

  uintT min_time = timestamps[0];
  uintT max_time = timestamps[timestamps.size() - 1];

  cout << "Time range: [" << min_time << ", " << max_time << "]" << endl;

  // Create time slot histogram (10 slots)
  const int num_slots = 10;
  uintT time_range = max_time - min_time + 1;
  uintT slot_size = max(1U, time_range / num_slots);

  vector<int> slot_counts(num_slots, 0);
  map<uintT, int> exact_timestamps;

  for (uintT timestamp : timestamps) {
    // Count in slots
    int slot = min(num_slots - 1, (int)((timestamp - min_time) / slot_size));
    slot_counts[slot]++;

    // Count exact timestamps
    exact_timestamps[timestamp]++;
  }

  cout << "\nTime slot distribution (10 slots):" << endl;
  for (int i = 0; i < num_slots; i++) {
    uintT slot_start = min_time + i * slot_size;
    uintT slot_end = min_time + (i + 1) * slot_size - 1;
    if (i == num_slots - 1) slot_end = max_time;

    cout << "  [" << setw(6) << slot_start << ", " << setw(6) << slot_end
         << "]: " << setw(6) << slot_counts[i] << " edges (" << setw(5) << fixed
         << setprecision(1) << (100.0 * slot_counts[i] / temporal_edges.size())
         << "%)" << endl;
  }

  // Show most common timestamps
  cout << "\nMost common timestamps:" << endl;
  vector<pair<uintT, int>> sorted_timestamps(exact_timestamps.begin(),
                                             exact_timestamps.end());
  sort(sorted_timestamps.begin(), sorted_timestamps.end(),
       [](const auto& a, const auto& b) { return a.second > b.second; });

  int show_count = min(10, (int)sorted_timestamps.size());
  for (int i = 0; i < show_count; i++) {
    cout << "  Time " << setw(6) << sorted_timestamps[i].first << ": "
         << setw(6) << sorted_timestamps[i].second << " edges" << endl;
  }

  // Verify edge count consistency
  cout << "\nVerification:" << endl;
  cout << "  Original graph edges: " << G.m << endl;
  cout << "  Temporal edges read: " << temporal_edges.size() << endl;
  cout << "  Match: " << (G.m == temporal_edges.size() ? "YES" : "NO") << endl;

  // Check for duplicate edges (shouldn't happen in CSR format)
  map<pair<uintT, uintT>, int> edge_counts;
  for (const auto& edge : temporal_edges) {
    edge_counts[{edge.u, edge.v}]++;
  }

  int duplicates = 0;
  for (const auto& pair : edge_counts) {
    if (pair.second > 1) {
      duplicates += pair.second - 1;
    }
  }

  cout << "  Duplicate edges: " << duplicates << endl;
}

int main(int argc, char* argv[]) {
  if (argc < 3) {
    cout << "Usage: " << argv[0]
         << " <input_graph> <output_temporal_graph> [max_timestamp] [seed]"
         << endl;
    cout << "  input_graph: Input plain graph file (PBBS format)" << endl;
    cout << "  output_temporal_graph: Output temporal graph file" << endl;
    cout << "  max_timestamp: Maximum timestamp (default: 10000)" << endl;
    cout << "  seed: Random seed (default: 42)" << endl;
    return 1;
  }

  string input_file = argv[1];
  string output_file = argv[2];
  uintT max_timestamp = (argc > 3) ? stoul(argv[3]) : 10000;
  int seed = (argc > 4) ? stoi(argv[4]) : 42;

  cout << "=== Temporal Graph Converter Test ===" << endl;
  cout << "Input file: " << input_file << endl;
  cout << "Output file: " << output_file << endl;
  cout << "Max timestamp: " << max_timestamp << endl;
  cout << "Seed: " << seed << endl;

  try {
    // Load original graph
    cout << "\nLoading original graph..." << endl;
    Graph<> original_graph;
    original_graph.read_graph(input_file.c_str());

    cout << "Original graph loaded:" << endl;
    cout << "  Vertices: " << original_graph.n << endl;
    cout << "  Edges: " << original_graph.m << endl;

    // Convert to temporal graph
    cout << "\nConverting to temporal graph..." << endl;
    save_temporal_graph(original_graph, output_file, max_timestamp, seed);

    // Analyze the converted temporal graph
    analyze_temporal_graph(original_graph, output_file);

    cout << "\n=== Test completed successfully! ===" << endl;

  } catch (const exception& e) {
    cerr << "Error: " << e.what() << endl;
    return 1;
  }

  return 0;
}
