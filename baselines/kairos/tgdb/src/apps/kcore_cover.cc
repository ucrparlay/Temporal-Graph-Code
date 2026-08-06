#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>
#include <vector>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

// Global timerse.
timer t0, t1;

/**** LIGRA app start ****/
/**
 * TemporalKCore.
 *
 * See: Ligra's K-Core app (KCore.C).
 */
struct Update_Deg {
  intE* Degrees;
  // Temporal version.
  time_t QueryStartTime;
  time_t QueryEndTime;

  Update_Deg(intE* _Degrees, time_t _QueryStartTime, time_t _QueryEndTime)
      : Degrees(_Degrees),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}
  inline bool update(uintE s, uintE d, intE edge_weight, intE edge_start_time,
                     intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            edge_start_time, edge_end_time,QueryStartTime, QueryEndTime)) {
      return 0;
    }

    // Update number of paths that cross by this vertex.
    // TODO: enforce additional temporal predicate constraints, such as SUCEEDS.
    Degrees[d]--;
    return 1;
  }

  inline bool updateAtomic(uintE s, uintE d, intE edge_weight,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
             edge_start_time, edge_end_time, QueryStartTime, QueryEndTime)) {
      return 0;
    }

    // Update number of paths that cross by this vertex.
    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    utils::writeAdd(&Degrees[d], -1);
    return 1;
  }
  inline bool cond(uintE d) { return Degrees[d] > 0; }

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
struct Deg_LessThan_K {
  vertex* V;
  uintE* coreNumbers;
  intE* Degrees;
  uintE k;
  Deg_LessThan_K(vertex* _V, intE* _Degrees, uintE* _coreNumbers, uintE _k)
      : V(_V), k(_k), Degrees(_Degrees), coreNumbers(_coreNumbers) {}
  inline bool operator()(uintE i) {
    if (Degrees[i] < k) {
      coreNumbers[i] = k - 1;
      Degrees[i] = 0;
      return 1;
    } else
      return 0;
  }
};

template <class vertex>
struct Deg_AtLeast_K {
  vertex* V;
  intE* Degrees;
  uintE k;
  Deg_AtLeast_K(vertex* _V, intE* _Degrees, uintE _k)
      : V(_V), k(_k), Degrees(_Degrees) {}
  inline bool operator()(uintE i) { return Degrees[i] >= k; }
};

// assumes symmetric graph
// 1) iterate over all remaining active vertices
// 2) for each active vertex, remove if induced degree < k. Any vertex removed
// has core-number (k-1) (part of (k-1)-core, but not k-core)
// 3) stop once no vertices are removed. Vertices remaining are in the k-core.
template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             time_t start_time, time_t end_time) {
  const long n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  bool* active = newA(bool, n);

  { parallel_for(long i = 0; i < n; i++) active[i] = 1; }
  vertexSubset Frontier(n, n, active);
  uintE* coreNumbers = newA(uintE, n);
  intE* Degrees = newA(intE, n);
  {
    parallel_for(long i = 0; i < n; i++) {
      coreNumbers[i] = 0;
      Degrees[i] = GA.V[i].getOutDegree();
    }
  }
  long largestCore = -1;
  for (long k = 1; k <= n; k++) {
    while (true) {
      vertexSubset toRemove = vertexFilter(
          Frontier, Deg_LessThan_K<vertex>(GA.V, Degrees, coreNumbers, k));
      vertexSubset remaining =
          vertexFilter(Frontier, Deg_AtLeast_K<vertex>(GA.V, Degrees, k));
      Frontier.del();
      Frontier = remaining;
      if (0 == toRemove.numNonzeros()) {  // fixed point. found k-core
        toRemove.del();
        break;
      } else {
        edge_map.temporalEdgeMap(
            GA, toRemove, Update_Deg(Degrees, start_time, end_time), -1,
            no_output);  //| dense_forward);  // testing out
        toRemove.del();
      }
    }
    if (Frontier.numNonzeros() == 0) {
      largestCore = k - 1;
      break;
    }
  }
  cout << "largestCore was " << largestCore << endl;
  Frontier.del();
  free(coreNumbers);
  free(Degrees);
}

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 4) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // Args needed for temporal version.
    std::cerr << " start_time    - start time of temporal K-Core" << std::endl;
    std::cerr << " end_time      - end time of temporal K-Core" << std::endl;

    return 0;
  }

  // Args needed for temporal k-core.
  time_t start_time = (time_t)strtoll(argv[2], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[3], NULL, 10);

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl << "Reading input file..." << std::endl;
  t0.start();
  graph<symmetricVertex> G = readGraph<symmetricVertex>(
      argv[1], false /* compressed */, true /* symmetric*/, false /* binary */,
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

  // Throwaway round to warm up caches.
  Compute(t_graph, G, start_time, end_time);

  // XXX: for faster experiments.
  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of TemporalKCore..."
            << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(t_graph, G, start_time, end_time);
    nextTime("runtime");
  }

  G.del();

  return 0;
}
