#include "gflags/gflags.h"
#include "io.h"
#include <fstream>

DEFINE_string(dataset, "/data/xding9001/temporal/binary/soc-bitcoin.bin", "Path to the dataset file");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);
  std::ifstream in(FLAGS_dataset, std::ios::binary);
  if (!in) {
    std::cerr << "Could not open file: " << FLAGS_dataset << "\n";
    return 1;
  }

  IO::GraphHeader header(FLAGS_dataset);

  std::cout << "num_vertices: " << header.num_vertices << "\n";
  std::cout << "num_unique_edges: " << header.num_unique_edges << "\n";
  std::cout << "total_updates: " << header.total_updates << "\n";
  std::cout << "vertex_id_type: " << IO::data_type_to_string(header.vertex_id_type) << "\n";
  std::cout << "timestamp_type: " << IO::data_type_to_string(header.timestamp_type) << "\n";

  auto [edges, num_vertices] =
    IO::get_unweighted_graph_edges_signal<uint32_t, uint32_t>(FLAGS_dataset, false, -1);
  
  for (int i = 0; i < 10; i++) {
    auto [src, dst, ts] = edges[i];
    std::cout << "Edge " << i << ": (" << src << ", " << dst << ") at " << ts << "\n";
  }

  return 0;
}
