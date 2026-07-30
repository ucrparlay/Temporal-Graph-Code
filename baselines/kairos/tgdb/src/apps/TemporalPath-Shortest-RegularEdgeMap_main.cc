#define WEIGHTED_TEMPORAL 1

#include <string.h>
#include <cstdlib>
#include <iostream>
#include <vector>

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
 * Temporal path: Shortest.
 */
struct Shortest_F {
  intE* EarliestArrivalTime;
  intE* Shortest;
  int* Visited;
  uintE QuerySourceVertexId;  // source vertex id for temporal query
  time_t QueryStartTime;      // start time of interval for temporal query
  time_t QueryEndTime;        // end time of interval for temporal query

  Shortest_F(intE* _EarliestArrivalTime, intE* _Shortest, int* _Visited,
             uintE _QuerySourceVertexId, time_t _QueryStartTime,
             time_t _QueryEndTime)
      : EarliestArrivalTime(_EarliestArrivalTime),
        Shortest(_Shortest),
        Visited(_Visited),
        QuerySourceVertexId(_QuerySourceVertexId),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}

  // update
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

    // Is not shorter.
    intE newDist = Shortest[s] + edge_weight;
    if (newDist >= Shortest[d]) {
      return 0;
    }

    // At this point we know that the path arrives earlier *and* is shorter.
    EarliestArrivalTime[d] = edge_end_time;
    Shortest[d] = newDist;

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

    // Earlier arrival time constraint.
    if (edge_end_time >= EarliestArrivalTime[d]) {
      return 0;
    }

    // Is not shorter.
    intE newDist = Shortest[s] + edge_weight;
    if (newDist >= Shortest[d]) {
      return false;
    }

    // At this point we know that the path arrives earlier *and* is shorter.
    return (writeMin(&EarliestArrivalTime[d], edge_end_time) &&
            writeMin(&Shortest[d], newDist) && CAS(&Visited[d], 0, 1));
  }

  // cond function always returns true
  inline bool cond(uintE d) { return cond_true(d); }
};

// reset visited vertices
struct Shortest_Vertex_F {
  int* Visited;
  Shortest_Vertex_F(int* _Visited) : Visited(_Visited) {}
  inline bool operator()(uintE i) {
    Visited[i] = 0;
    return 1;
  }
};

template <class vertex>
void Compute(graph<vertex>& GA, long start_vertex_id, long source_vertex_id,
             time_t start_time, time_t end_time) {
  long n = GA.n;

  // initialize Shortest to "infinity"
  intE* Shortest = newA(intE, n);
  { parallel_for(long i = 0; i < n; i++) Shortest[i] = INT_MAX / 2; }
  Shortest[start_vertex_id] = 0;

  // initialize EarliestArrivalTime to "infinity" for all but the source vertex.
  intE* EarliestArrivalTime = newA(intE, n);
  { parallel_for(long i = 0; i < n; i++) EarliestArrivalTime[i] = INT_MAX; }
  EarliestArrivalTime[source_vertex_id] = start_time;

  int* Visited = newA(int, n);
  { parallel_for(long i = 0; i < n; i++) Visited[i] = 0; }

  vertexSubset Frontier(n, start_vertex_id);  // initial frontier

  long round = 0;
  while (!Frontier.isEmpty()) {
    if (round == n) {
      // negative weight cycle
      { parallel_for(long i = 0; i < n; i++) Shortest[i] = -(INT_E_MAX / 2); }
      break;
    }
    vertexSubset output =
        edgeMap(GA, Frontier,
                Shortest_F(EarliestArrivalTime, Shortest, Visited,
                           source_vertex_id, start_time, end_time),
                GA.m / 20, dense_forward);
    vertexMap(output, Shortest_Vertex_F(Visited));
    Frontier.del();
    Frontier = output;
    round++;
  }

  /*
    // Print shortest path lenghts for all vertices.
    for(long i = 0; i < n; i++) {
      std::cerr << "Shortest[" << i << "] = " << Shortest[i] << std::endl;
    }
  */

  Frontier.del();
  free(Visited);
  free(EarliestArrivalTime);
  free(Shortest);
}
/**** LIGRA TemporalPath Shortest ****/

int parallel_main(int argc, char* argv[]) {
  if (argc != 5) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_vertex start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // See temporal paths paper for algo definition:
    std::cerr << " source_vertex - vertex id of origin (comma-separated list)"
              << std::endl;
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Args needed for temporal version.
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

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "num_source_vertices=" << source_vertices.size() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  std::cerr << std::endl;

  // Throwaway run to warm up caches.
  for (size_t i = 0; i < source_vertices.size(); i++) {
    uint64_t source_vertex_id = source_vertices[i];
    Compute(G, source_vertex_id /* start_vertex_id */, source_vertex_id,
            start_time, end_time);
  }

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of Shortest..."
            << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    // Timer includes time it takes to run over all input source vertices.
    for (size_t i = 0; i < source_vertices.size(); i++) {
      uint64_t source_vertex_id = source_vertices[i];
      Compute(G, source_vertex_id /* start_vertex_id */, source_vertex_id,
              start_time, end_time);
    }
    nextTime("runtime");
  }

  G.del();

  return 0;
}
