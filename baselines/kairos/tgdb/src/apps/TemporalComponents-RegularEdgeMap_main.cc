#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>

#include "core/OrderingPredicates.h"

// clang-format off
//
// include order matters here; need to remove pbbs and use just ligra
#include "pbbs/common/gettime.h"
#include "pbbs/common/sampleSort.h"
#include "pbbs/common/sequence.h"
#include "ligra/vertex.h"  // needed to remove ambiguity from ::sequence
#include "ligra/ligra_app.h"
// clang-format on

// Global timers.
timer t0;

/**** LIGRA app start ****/
/**
 * Connected Components.
 *
 * See: Ligra's Components app (Components.C).
 */
struct CC_F {
  // Temporal version.
  time_t QueryStartTime;
  time_t QueryEndTime;

  uintE *IDs, *prevIDs;
  CC_F(uintE* _IDs, uintE* _prevIDs, time_t _QueryStartTime,
       time_t _QueryEndTime)
      : IDs(_IDs),
        prevIDs(_prevIDs),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}
  inline bool update(uintE s, uintE d, intE edge_weight /* unused */,
                     intE edge_start_time,
                     intE edge_end_time) {  // Update function writes min ID
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as SUCEEDS.
    uintE origID = IDs[d];
    if (IDs[s] < origID) {
      IDs[d] = min(origID, IDs[s]);
      if (origID == prevIDs[d]) return true;
    }
    return false;
  }
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight /* unused */,
                           intE edge_start_time,
                           intE edge_end_time) {  // atomic Update
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    uintE origID = IDs[d];
    return (writeMin(&IDs[d], IDs[s]) && origID == prevIDs[d]);
  }
  inline bool cond(uintE d) { return cond_true(d); }  // does nothing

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

// function used by vertex map to sync prevIDs with IDs
struct CC_Vertex_F {
  uintE *IDs, *prevIDs;
  CC_Vertex_F(uintE* _IDs, uintE* _prevIDs) : IDs(_IDs), prevIDs(_prevIDs) {}
  inline bool operator()(uintE i) {
    prevIDs[i] = IDs[i];
    return 1;
  }
};
/**** LIGRA Components ****/

template <class vertex>
void Compute(graph<vertex>& GA, time_t start_time, time_t end_time) {
  long n = GA.n;
  uintE *IDs = newA(uintE, n), *prevIDs = newA(uintE, n);
  { parallel_for(long i = 0; i < n; i++) IDs[i] = i; }  // initialize unique IDs

  bool* frontier = newA(bool, n);
  { parallel_for(long i = 0; i < n; i++) frontier[i] = 1; }
  vertexSubset Frontier(n, n,
                        frontier);  // initial frontier contains all vertices

  while (!Frontier.isEmpty()) {  // iterate until IDS converge
    vertexMap(Frontier, CC_Vertex_F(IDs, prevIDs));
    vertexSubset output =
        edgeMap(GA, Frontier, CC_F(IDs, prevIDs, start_time, end_time),
                GA.m / 20, dense_forward);
    Frontier.del();
    Frontier = output;
  }
  Frontier.del();
  free(IDs);
  free(prevIDs);
}

int parallel_main(int argc, char* argv[]) {
  if (argc != 4) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Args needed for temporal version.
  time_t start_time = (time_t)strtoll(argv[2], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[3], NULL, 10);

  std::cerr << std::endl << "Reading input file..." << std::endl;
  graph<symmetricVertex> G = readGraph<symmetricVertex>(
      argv[1], false /* compressed */, true /* symmetric*/, false /* binary */,
      false /* mmap */);

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << std::endl;

  // Throwaway round to warm up caches.
  Compute(G, start_time, end_time);

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of BellmanFord..."
            << std::endl;
  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(G, start_time, end_time);
    nextTime("runtime");
  }

  G.del();

  return 0;
}
