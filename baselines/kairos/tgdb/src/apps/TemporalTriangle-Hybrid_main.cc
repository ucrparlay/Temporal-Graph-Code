#define WEIGHTED_TEMPORAL 1

#include <string.h>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "ligra/quickSort.h"
#include "pbbs/common/gettime.h"

// Global timers.
timer t0, t1;

// assumes sorted neighbor lists
template <class vertex>
long countCommon(vertex& A, vertex& B, uintE a, uintE b) {
  uintT i = 0, j = 0, nA = A.getOutDegree(), nB = B.getOutDegree();
  uintE *nghA = (uintE*)A.getOutNeighbors(),
        *nghB = (uintE*)B.getOutNeighbors();
  long ans = 0;
  while (i < nA && j < nB && nghA[i] < a &&
         nghB[j] < b) {  // count "directed" triangles
    if (nghA[i] == nghB[j])
      i++, j++, ans++;
    else if (nghA[i] < nghB[j])
      i++;
    else
      j++;
  }
  return ans;
}

template <class vertex>
struct countF {  // for edgeMap
  vertex* V;
  long* counts;
  time_t QueryStartTime;  // start time of interval for temporal query
  time_t QueryEndTime;    // end time of interval for temporal query

  countF(vertex* _V, long* _counts, time_t _QueryStartTime,
         time_t _QueryEndTime)
      : V(_V),
        counts(_counts),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}
  inline bool update(uintE s, uintE d, intE edge_weight, intE edge_start_time,
                     intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    if (s > d)  // only count "directed" triangles
      writeAdd(&counts[s], countCommon<vertex>(V[s], V[d], s, d));
    return 1;
  }

  // atomic version of update
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    if (s > d)  // only count "directed" triangles
      writeAdd(&counts[s], countCommon<vertex>(V[s], V[d], s, d));
    return 1;
  }
  inline bool cond(uintE d) { return cond_true(d); }  // does nothing
};

struct intLT {
  bool operator()(uintT a, uintT b) { return a < b; };
};

template <class vertex>
struct initF {  // for vertexMap to initial counts and sort neighbors for
                // merging
  vertex* V;
  long* counts;
  initF(vertex* _V, long* _counts) : V(_V), counts(_counts) {}
  inline bool operator()(uintE i) {
    counts[i] = 0;
    quickSort(V[i].getOutNeighbors(), V[i].getOutDegree(), intLT());
    return 1;
  }
};

template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             time_t start_time, time_t end_time) {
  uintT n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  long* counts = newA(long, n);
  bool* frontier = newA(bool, n);
  { parallel_for(long i = 0; i < n; i++) frontier[i] = 1; }
  vertexSubset Frontier(n, n, frontier);  // frontier contains all vertices

  vertexMap(Frontier, initF<vertex>(GA.V, counts));
  edge_map.temporalEdgeMap(GA, Frontier,
                           countF<vertex>(GA.V, counts, start_time, end_time),
                           -1, no_output);
  long count = ligra::sequence::plusReduce(counts, n);
  cout << "triangle count = " << count << endl;
  Frontier.del();
  free(counts);
}
/**** LIGRA app end ****/

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 4) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // Temporal interval:
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Args needed for temporal path (earliest arrival time).
  time_t start_time = (time_t)strtoll(argv[2], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[3], NULL, 10);

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl << "Reading input file..." << std::endl;
  t0.start();
  graph<asymmetricVertex> G = readGraph<asymmetricVertex>(
      argv[1], false /* compressed */, false /* symmetric*/, false /* binary */,
      false /* mmap */);
  t0.stop();

  // Create temporal graph PST index from Ligra CSR.
  std::cerr << std::endl << "Building Temporal Graph..." << std::endl;
  t1.start();
  TemporalGraphV2 t_graph(G);
  t1.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << t_graph.NumVertices() << std::endl;
  std::cerr << "num_edges=" << t_graph.NumEdges() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << "timing:" << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  // Throwaway first run to warm up caches.
  Compute(t_graph, G, start_time, end_time);

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds
            << " rounds of TemporalPath (Earliest Arrival)..." << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(t_graph, G, start_time, end_time);
    nextTime("runtime");
  }

  G.del();

  return 0;
}
