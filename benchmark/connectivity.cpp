
#include "am_tree_lazy.h"
#include "dsu_parallel.h"
#include "gflags/gflags.h"
#include "parlay/internal/get_time.h"
#include "temporal_graph.h"

DEFINE_string(dataset, "/data/xding9001/temporal/wiki-talk-temporal.txt",
              "Path to the dataset file");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  auto [n, edges] = ReadTemporalGraphFromTxt(FLAGS_dataset);

  for (int r = 0; r < 5; r++) {
    AMTreeLazy<Stitch> am_tree(n);
    parlay::internal::timer t;
    for (auto& e : edges) {
      am_tree.Insert(e.u, e.v, e.temporal_info);
    }
    std::cout << "Time for AM-tree: " << t.stop() << " seconds" << std::endl;
  }

  TemporalTimestampGraph<int> G(n, edges);
  for (int r = 0; r < 5; r++) {
    ParallelDSU<uintV> dsu(n);
    parlay::internal::timer t;
    parlay::parallel_for(0, n, [&](size_t i) {
      auto edges = G.GetEdges(i);
      for (auto& e : edges) {
        dsu.Unite(e.u, e.v);
      }
    });
    std::cout << "Time for Parallel DSU: " << t.stop() << " seconds"
              << std::endl;
  }

  return 0;
}
