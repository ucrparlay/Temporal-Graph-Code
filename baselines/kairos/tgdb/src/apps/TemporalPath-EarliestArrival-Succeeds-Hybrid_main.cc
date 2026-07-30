#define WEIGHTED_TEMPORAL 1

#include <string.h>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

// Global timers.
timer t0, t1;

/**** LIGRA app start ****/
/**
 * Temporal shortest path: earliest arrival time, AKA "foremost".
 *
 * See also: Ligra's Bellman-Ford shortest path implementation.
 */
struct EarliestArrival_F {
  intE* EarliestArrivalTime;
  int* Visited;
  uintE QuerySourceVertexId;  // source vertex id for temporal query
  time_t QueryStartTime;      // start time of interval for temporal query
  time_t QueryEndTime;        // end time of interval for temporal query

  EarliestArrival_F(intE* _EarliestArrivalTime, int* _Visited,
                    uintE _QuerySourceVertexId, time_t _QueryStartTime,
                    time_t _QueryEndTime)
      : EarliestArrivalTime(_EarliestArrivalTime),
        Visited(_Visited),
        QuerySourceVertexId(_QuerySourceVertexId),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}

  // update
  //
  // See Algo 1 from "Path Problems in Temporal Graphs".
  inline bool update(uintE s, uintE d, intE edge_weight, intE edge_start_time,
                     intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // This is acting as SUCCEEDS ordering predicate.
    if (edge_start_time < EarliestArrivalTime[s]) {
      return 0;
    }

    // Earlier arrival time constraint.
    if (edge_end_time >= EarliestArrivalTime[d]) {
      return 0;
    }

    // If we get here, then we found a path with earlier arrival and that meets
    // temporal path constraints.
    EarliestArrivalTime[d] = edge_end_time;

    // Mark visited.
    //
    // NOTE: here we're assuming only one edge from u to v.
    if (Visited[d] == 0) {
      Visited[d] = 1;
      return 1;
    }

    return 0;
  }

  // atomic version of update
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // This is acting as SUCCEEDS ordering predicate.
    if (edge_start_time < EarliestArrivalTime[s]) {
      return 0;
    }

    // And this is the earlier arrival time path check.
    if (edge_end_time >= EarliestArrivalTime[d]) {
      return 0;
    }

    return (writeMin(&EarliestArrivalTime[d], edge_end_time) &&
            CAS(&Visited[d], 0, 1));
  }

  // cond function always returns true
  inline bool cond(uintE d) { return cond_true(d); }

  // End time of edge arriving at vertex d: application is in charge of defining
  // the semantics of aggregate function that keeps only one value per vertex.
  // E.g., in the case of earliest arrival times, this is always whichever is
  // the earliest arriving end time.
  //
  // XXX: this adds a (perhaps unnecessary) copy at query time.
  inline intE previousEndTime(uintE d) { return EarliestArrivalTime[d]; }
};

// reset visited vertices
struct EarliestArrival_Vertex_F {
  int* Visited;
  EarliestArrival_Vertex_F(int* _Visited) : Visited(_Visited) {}
  inline bool operator()(uintE i) {
    Visited[i] = 0;
    return 1;
  }
};

template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             long source_vertex_id, time_t start_time, time_t end_time) {
  long n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  // initialize EarliestArrivalTime to "infinity" for all but the source vertex.
  intE* EarliestArrivalTime = newA(intE, n);
  { parallel_for(long i = 0; i < n; i++) EarliestArrivalTime[i] = INT_MAX; }
  EarliestArrivalTime[source_vertex_id] = start_time;

  int* Visited = newA(int, n);
  { parallel_for(long i = 0; i < n; i++) Visited[i] = 0; }

  vertexSubset Frontier(n, source_vertex_id);  // initial frontier

  while (!Frontier.isEmpty()) {
    vertexSubset output = edge_map.temporalEdgeMap(
        GA, Frontier,
        EarliestArrival_F(EarliestArrivalTime, Visited, source_vertex_id,
                          start_time, end_time),
        GA.m / 20, dense_forward);
    //        edgeMap(GA, Frontier,
    //                EarliestArrival_F(EarliestArrivalTime, Visited,
    //                                  source_vertex_id, start_time, end_time),
    //                GA.m / 20, dense_forward);
    vertexMap(output, EarliestArrival_Vertex_F(Visited));
    Frontier.del();
    Frontier = output;
  }

  // Print earliest arrival times for all vertices.
  for (long i = 0; i < n; i++) {
    std::cerr << "EarliestArrivalTime[" << i << "] = " << EarliestArrivalTime[i]
              << std::endl;
  }

  Frontier.del();
  free(Visited);
  free(EarliestArrivalTime);
}
/**** LIGRA app end ****/

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 5) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file source_vertex start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // See temporal paths paper Algo 1:
    std::cerr << " source_vertex - vertex id of origin (comma-separated list)"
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

  time_t start_time = (time_t)strtoll(argv[3], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[4], NULL, 10);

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
  TemporalGraphV2 t_graph(G, ordering_predicates::PathStitchingOp::kSucceeds);
  t1.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << t_graph.NumVertices() << std::endl;
  std::cerr << "num_edges=" << t_graph.NumEdges() << std::endl;
  std::cerr << "num_source_vertices=" << source_vertices.size() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << "timing:" << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  // Throwaway first run to warm up caches.
  for (size_t i = 0; i < source_vertices.size(); i++) {
    uint64_t source_vertex_id = source_vertices[i];
    Compute(t_graph, G, source_vertex_id, start_time, end_time);
  }

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds
            << " rounds of TemporalPath (Earliest Arrival)..." << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    // Timer includes time it takes to run over all input source vertices.
    for (size_t i = 0; i < source_vertices.size(); i++) {
      uint64_t source_vertex_id = source_vertices[i];
      Compute(t_graph, G, source_vertex_id, start_time, end_time);
    }
    nextTime("runtime");
  }

  G.del();

  return 0;
}
