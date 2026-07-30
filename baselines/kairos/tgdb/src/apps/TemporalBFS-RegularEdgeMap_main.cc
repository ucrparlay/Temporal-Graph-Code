#define WEIGHTED_TEMPORAL 1

#include <string.h>
#include <cstdlib>
#include <iostream>
#include <vector>

// clang-format off
//
// include order matters here; need to remove pbbs and use just ligra
#include "pbbs/common/gettime.h"
#include "pbbs/common/sampleSort.h"
#include "pbbs/common/sequence.h"
#include "ligra/vertex.h"  // needed to remove ambiguity from ::sequence
#include "ligra/ligra_app.h"
// clang-format on

#include "core/OrderingPredicates.h"

// Global timers.
timer t0;

/**** LIGRA BFS ****/
struct BFS_F {
  // Temporal version.
  time_t QueryStartTime;
  time_t QueryEndTime;
  uintE* Parents;
  BFS_F(uintE* _Parents, time_t _QueryStartTime, time_t _QueryEndTime)
      : Parents(_Parents) {}

  // Update
  inline bool update(uintE s, uintE d, intE edge_weight /* unused */,
                     intE edge_start_time, intE edge_end_time) {
    // XXX: should move this into prefiltering step over the input graph.
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    if (Parents[d] == UINT_E_MAX) {
      Parents[d] = s;
      return 1;
    } else
      return 0;
  }

  // atomic version of Update
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight /* unused */,
                           intE edge_start_time, intE edge_end_time) {
    // XXX: should move this into prefiltering step over the input graph.
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as SUCEEDS.
    return (CAS(&Parents[d], UINT_E_MAX, s));
  }

  // cond function checks if vertex has been visited yet
  inline bool cond(uintE d) { return (Parents[d] == UINT_E_MAX); }

  // End time of edge arriving at vertex d: application is in charge of defining
  // the semantics of aggregate function that keeps only one value per vertex.
  // E.g., in the case of earliest arrival times, this is always whichever is
  // the earliest arriving end time.
  //
  // XXX: this adds a (perhaps unnecessary) copy at query time.
  inline intE previousEndTime(uintE d) {
    // TODO: save earliest arrival time for pagerank. It is correct to return
    // query start time, regardless, but should double check that this is the
    // case. return EarliestArrivalTime[d];
    return QueryStartTime;
  }
};

template <class vertex>
void Compute(graph<vertex>& GA, long start_vertex_id, time_t start_time,
             time_t end_time) {
  long n = GA.n;
  // creates Parents array, initialized to all -1, except for start
  uintE* Parents = newA(uintE, n);
  parallel_for(long i = 0; i < n; i++) Parents[i] = UINT_E_MAX;
  Parents[start_vertex_id] = start_vertex_id;
  vertexSubset Frontier(n, start_vertex_id);  // creates initial frontier
  while (!Frontier.isEmpty()) {               // loop until frontier is empty
    vertexSubset output =
        edgeMap(GA, Frontier, BFS_F(Parents, start_time, end_time), GA.m / 20,
                dense_forward);
    Frontier.del();
    Frontier = output;  // set new frontier
  }
  Frontier.del();
  free(Parents);
}
/**** LIGRA BFS ****/

int parallel_main(int argc, char* argv[]) {
  if (argc != 5) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file source_vertex start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    std::cerr << " start_vertices - vertex id of origin (comma-separated list)"
              << std::endl;
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Args needed for temporal path (earliest arrival time).
  std::vector<uint64_t> source_vertices;
  /*
    for (uint64_t i = 0; i < 10; i++) {
      source_vertices.push_back(i);
    }
  */
  char* pch = strtok(argv[2], ",");
  while (pch != NULL) {
    source_vertices.push_back(strtoull(pch, NULL, 10));
    pch = strtok(NULL, ",");
  }
  if (source_vertices.size() == 0) {
    std::cerr
        << "Could not parse list of comma-separated source vertices. Exiting."
        << std::endl;
    return 1;
  }

  // Args needed for temporal version.
  time_t start_time = (time_t)strtoll(argv[3], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[4], NULL, 10);

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl << "Reading input file..." << std::endl;
  t0.start();
  graph<symmetricVertex> G = readGraph<symmetricVertex>(
      argv[1], false /* compressed */, true /* symmetric*/, false /* binary */,
      false /* mmap */);
  t0.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "num_source_vertices=" << source_vertices.size() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  std::cerr << std::endl;

  // Throwaway round to warm up caches.
  for (size_t i = 0; i < source_vertices.size(); i++) {
    uint64_t source_vertex_id = source_vertices[i];
    Compute(G, source_vertex_id /* start_vertex_id */, start_time, end_time);
  }

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of BFS..." << std::endl;
  for (int i = 0; i < num_rounds; i++) {
    startTime();
    // Timer includes time it takes to run over all input source vertices.
    for (size_t i = 0; i < source_vertices.size(); i++) {
      uint64_t source_vertex_id = source_vertices[i];
      Compute(G, source_vertex_id /* start_vertex_id */, start_time, end_time);
    }
    nextTime("runtime");
  }

  G.del();

  return 0;
}
