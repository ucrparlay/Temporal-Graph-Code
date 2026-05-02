#include <iostream>
#include <string>
#include <vector>

#include "algorithms/algo/bfs.h"
#include "am_tree_lazy.h"
#include "utils/dsu_parallel.h"
#include "temporal_graph.h"
#include "gflags/gflags.h"
#include "parlay/internal/get_time.h"

using namespace std;

DEFINE_string(dataset, "/data/xding9001/temporal/wiki-talk-temporal.txt", "Path to the dataset file");
DEFINE_string(problem, "bfs", "Problem to solve: bfs, connectivity");
//DEFINE_int32(rounds, 5, "Number of rounds to run");
//DEFINE_uint32(source, 2, "Source vertex for BFS");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  auto [n, edges] = ReadTemporalGraphFromTxt(FLAGS_dataset);
  std::cout << "n = " << n << ", m = " << edges.size() << std::endl;

  if (FLAGS_problem == "bfs") {
    TemporalTimestampGraph<int> G(n, edges);
    std::cout << "n = " << G.num_vertices() << ", m = " << G.num_edges() << std::endl;

    for (int r = 0; r < FLAGS_rounds; r++) {
      parlay::internal::timer t;
      auto frontiers = BFS(FLAGS_source, G);
      std::cout << "Time for BFS: " << t.stop() << " seconds" << std::endl;
      std::cout << "frontiers sizes: ";
      for (size_t i = 0; i < frontiers.size(); i++) {
        std::cout << frontiers[i].size() << " ";
      }
      std::cout << std::endl;
    }
  } else if (FLAGS_problem == "connectivity") {
    // Run AM-tree
    for (int r = 0; r < FLAGS_rounds; r++) {
      AMTreeLazy<Stitch> am_tree(n);
      parlay::internal::timer t;
      for (auto& e : edges) {
        am_tree.Insert(e.u, e.v, e.temporal_info);
      }
      std::cout << "Time for AM-tree: " << t.stop() << " seconds" << std::endl;
    }

    // Run Parallel DSU
    TemporalTimestampGraph<int> G(n, edges);
    for (int r = 0; r < FLAGS_rounds; r++) {
      ParallelDSU<uintV> dsu(n);
      parlay::internal::timer t;
      parlay::parallel_for(0, n, [&](size_t i) {
        auto edges = G.GetEdges(i);
        for (auto& e : edges) {
          dsu.Unite(e.u, e.v);
        }
      });
      std::cout << "Time for Parallel DSU: " << t.stop() << " seconds" << std::endl;
    }
  } else {
    std::cerr << "Unknown problem: " << FLAGS_problem << std::endl;
    return 1;
  }

  return 0;
}
