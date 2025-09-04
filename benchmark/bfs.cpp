#include "bfs.h"

#include <iostream>

#include "gflags/gflags.h"

using namespace std;

DEFINE_uint32(n, 5, "number of vertices");
DEFINE_uint32(m, 10, "number of edges");
DEFINE_string(file, "", "graph file path");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  TemporalTimestampGraph<int> graph(FLAGS_file);

  std::cout << "n = " << FLAGS_n << ", m = " << FLAGS_m << std::endl;
  std::cout << "n = " << graph.num_vertices() << ", m = " << graph.num_edges()
            << std::endl;

  return 0;
}
