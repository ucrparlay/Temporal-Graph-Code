#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>
#include <tuple>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

// Global timers.
timer t0, t1;

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 5) {
    std::cerr << "argc=" << argc << std::endl;
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;
    std::cerr << " min_degree    - min degree cutoff for indexing" << std::endl;

    return 0;
  }

  time_t start_time = (time_t)strtoll(argv[2], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[3], NULL, 10);
  size_t min_degree_cutoff = static_cast<size_t>(strtoll(argv[4], NULL, 10));

  // Read Ligra adjacency weighted temporal graph.
  t0.start();
  std::cerr << std::endl << "Reading input file..." << std::endl;
  graph<asymmetricVertex> G = readGraph<asymmetricVertex>(
      argv[1], false /* compressed */, false /* symmetric*/, false /* binary */,
      false /* mmap */);
  t0.stop();

  // Create temporal graph PST index from Ligra CSR.
  std::cerr << std::endl << "Building Temporal Graph..." << std::endl;

  t1.start();
  TemporalGraphV2 t_graph(
      G, ordering_predicates::PathStitchingOp::kNone /* ordering_predicate */,
      false /* should_use_pmem */, min_degree_cutoff);
  t1.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << t_graph.NumVertices() << std::endl;
  std::cerr << "num_edges=" << t_graph.NumEdges() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << "min_degree_cutoff=" << min_degree_cutoff << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  startTime();
  // TODO: maybe sample vertices instead of retrieving results for all of them.
  std::tuple<int, int, int, int, int, int> stats =
      t_graph.CalculateOutCardinalityEstimatorAccuracy(start_time, end_time);
  nextTime("runtime");

  std::cerr << "card_error_50th=" << std::get<0>(stats) << std::endl;
  std::cerr << "card_error_95th=" << std::get<1>(stats) << std::endl;
  std::cerr << "card_error_99th=" << std::get<2>(stats) << std::endl;
  std::cerr << "abs_card_error_50th=" << std::get<3>(stats) << std::endl;
  std::cerr << "abs_card_error_95th=" << std::get<4>(stats) << std::endl;
  std::cerr << "abs_card_error_99th=" << std::get<5>(stats) << std::endl;

  G.del();

  return 0;
}
