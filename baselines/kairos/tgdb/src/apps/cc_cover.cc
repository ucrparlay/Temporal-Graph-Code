#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>
#include <unordered_map>


#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

// Global timers.
timer t0, t1;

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

  // Update function writes min ID
  inline bool update(uintE s, uintE d, intE edge_weight /* unused */,
                     intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            edge_start_time, edge_end_time, QueryStartTime, QueryEndTime)) {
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

  // atomic update
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight /* unused */,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            edge_start_time, edge_end_time,QueryStartTime, QueryEndTime)) {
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
uintE *res;
template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             time_t start_time, time_t end_time) {
  long n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  uintE *IDs = newA(uintE, n), *prevIDs = newA(uintE, n);
  { parallel_for(long i = 0; i < n; i++) IDs[i] = i; }  // initialize unique IDs

  bool* frontier = newA(bool, n);
  { parallel_for(long i = 0; i < n; i++) frontier[i] = 1; }
  vertexSubset Frontier(n, n,
                        frontier);  // initial frontier contains all vertices

  while (!Frontier.isEmpty()) {  // iterate until IDS converge
    vertexMap(Frontier, CC_Vertex_F(IDs, prevIDs));
    vertexSubset output = edge_map.temporalEdgeMap(
        GA, Frontier, CC_F(IDs, prevIDs, start_time, end_time), GA.m / 20,
        dense_forward);
    Frontier.del();
    Frontier = output;
  }
  Frontier.del();
    res=IDs;
 // free(IDs);
  free(prevIDs);
}

int parallel_main(int argc, char* argv[]) {
  using namespace core;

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

  // Read Ligra adjacency weighted temporal graph.
  t0.start();
  std::cerr << std::endl << "Reading input file..." << std::endl;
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
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  // Throwaway round to warm up caches.
  Compute(t_graph, G, start_time, end_time);

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of BellmanFord..."
            << std::endl;
  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(t_graph, G, start_time, end_time);
    nextTime("runtime");
  }
    std::unordered_map<uintE, size_t> cnt;

    for (long i = 0; i < G.n; i++) {
        cnt[res[i]]++;
    }

    size_t largest = 0;
    for (auto &kv : cnt)
        largest = std::max(largest, kv.second);

    std::cout << "num_components=" << cnt.size() << std::endl;
    std::cout << "largest_component=" << largest << std::endl;

  G.del();

  return 0;
}
int main(int argc, char* argv[]) {
    return parallel_main(argc, argv);
}