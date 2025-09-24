
#include "am_tree_lazy.h"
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

  // TemporalTimestampGraph<int> G(n, edges);
  // for (int r = 0; r < 5; r++) {
  //   auto edges = G.GetEdges(0, 1000000000);
  // }

  return 0;
}