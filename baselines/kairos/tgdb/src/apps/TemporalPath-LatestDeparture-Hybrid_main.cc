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
 * Temporal shortest path: latest departure time, AKA "reverse foremost".
 *
 * See also: Ligra's Bellman-Ford shortest path implementation.
 */
struct LatestDeparture_F {
  intE* LatestDepartureTime;
  int* Visited;
  uintE QueryTargetVertexId;  // target vertex id for temporal query
  time_t QueryStartTime;      // start time of interval for temporal query
  time_t QueryEndTime;        // end time of interval for temporal query

  LatestDeparture_F(intE* _LatestDepartureTime, int* _Visited,
                    uintE _QueryTargetVertexId, time_t _QueryStartTime,
                    time_t _QueryEndTime)
      : LatestDepartureTime(_LatestDepartureTime),
        Visited(_Visited),
        QueryTargetVertexId(_QueryTargetVertexId),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}

  // update
  //
  // See Algo 2 from "Path Problems in Temporal Graphs".
  inline bool update(uintE s, uintE d, intE edge_weight, intE edge_start_time,
                     intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // This is acting as a SUCCEEDS ordering predicate.
    bool is_unset = LatestDepartureTime[s] < 0;
    if (!is_unset && edge_end_time > LatestDepartureTime[s]) {
      return 0;
    }

    // Does not leave later.
    if (edge_start_time <= LatestDepartureTime[d]) {
      return 0;
    }

    // If we got here, then we found a path with later departure that meets
    // temporal path constraints.
    LatestDepartureTime[d] = edge_start_time;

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
  //
  // See Algo 2 of "Path Problems in Temporal Graphs".
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // This is acting as a SUCCEEDS ordering predicate.
    bool is_unset = LatestDepartureTime[s] < 0;
    if (!is_unset && edge_end_time > LatestDepartureTime[s]) {
      return 0;
    }

    // Does not leave later.
    if (edge_start_time <= LatestDepartureTime[d]) {
      return 0;
    }

    return (utils::writeMax(&LatestDepartureTime[d], edge_start_time) &&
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
  inline intE previousEndTime(uintE d) {
    // This is actually recording *START TIME*, right? RIGHT? The graph is
    // reversed though, so, technically it *could* be recording end time.
    return LatestDepartureTime[d];
  }
};

// reset visited vertices
struct LatestDeparture_Vertex_F {
  int* Visited;
  LatestDeparture_Vertex_F(int* _Visited) : Visited(_Visited) {}
  inline bool operator()(uintE i) {
    Visited[i] = 0;
    return 1;
  }
};

template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             long target_vertex_id, time_t start_time, time_t end_time) {
  long n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  // initialize LatestDepartureTime to *negative* "infinity" for all but the
  // target vertex.
  intE* LatestDepartureTime = newA(intE, n);
  {
    parallel_for(long i = 0; i < n; i++) LatestDepartureTime[i] =
        -(INT_MAX / 2);
  }
  LatestDepartureTime[target_vertex_id] = end_time;

  int* Visited = newA(int, n);
  { parallel_for(long i = 0; i < n; i++) Visited[i] = 0; }

  vertexSubset Frontier(n, target_vertex_id);  // initial frontier

  while (!Frontier.isEmpty()) {
    vertexSubset output = edge_map.temporalEdgeMap(
        GA, Frontier,
        LatestDeparture_F(LatestDepartureTime, Visited, target_vertex_id,
                          start_time, end_time),
        GA.m / 20, dense_forward);
    //      edgeMap(GA, Frontier,
    //                LatestDeparture_F(LatestDepartureTime, Visited,
    //                                  target_vertex_id, start_time, end_time),
    //                GA.m / 20, dense_forward);
    vertexMap(output, LatestDeparture_Vertex_F(Visited));
    Frontier.del();
    Frontier = output;
  }

  /*
    // Print latest departure times for all vertices.
    for (long i = 0; i < n; i++) {
      std::cerr << "LatestDepartureTime[" << i << "] = " <<
    LatestDepartureTime[i]
                << std::endl;
    }
  */

  Frontier.del();
  free(Visited);
  free(LatestDepartureTime);
}
/**** LIGRA app end ****/

/**
 * If running this in bash, you can populate the start_time and end_time fields
 * using the "date" *nix utility as follows:
 *
 *   now=`date +%s`; start=$((now + 1000)); end=$((start + 1000)); \
 *   ./build/apps/temporalpath-latestdeparture 100000 3000 2 $start $end
 *
 */
int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 5) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file target_vertex start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // See temporal paths paper for algo definition:
    std::cerr
        << " target_vertex - vertex id of destination (comma-separated list)"
        << std::endl;
    std::cerr << " start_time    - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time      - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Args needed for temporal path (latest departure time).
  std::vector<uint64_t> target_vertices;
  /*
    for (uint64_t i = 0; i < 10; i++) {
      target_vertices.push_back(i);
    }
  */
  char* pch = strtok(argv[2], ",");
  while (pch != NULL) {
    target_vertices.push_back(strtoull(pch, NULL, 10));
    pch = strtok(NULL, ",");
  }
  if (target_vertices.size() == 0) {
    std::cerr
        << "Could not parse list of comma-separated target vertices. Exiting."
        << std::endl;
    return 1;
  }

  time_t start_time = (time_t)strtoll(argv[3], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[4], NULL, 10);

  // NOTE: The "latest departure time" algo actually only works correctly if
  // edges are reversed, which is a crucial detail that seems to have been left
  // out of the "Path Problems in Temporal Graphs".
  //  TemporalEdgeStream edge_stream(num_edges, 0, max_id, true /* is_reverse
  //  */);
  //
  // XXX: According to the authors, for the one-pass algo the order matters.
  // For latest-departure time it needs to be in "reverse edge stream order",
  // hence the use of reverse iterators below. It doesn't seem to be the case
  // though, as I get the exact same results regardless of the "stream order"
  // for a number of toy examples.
  // std::sort(edges.rbegin(), edges.rend(), TemporalEdgeCmp());

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl << "Reading input file..." << std::endl;
  t0.start();
  graph<asymmetricVertex> G = readGraph<asymmetricVertex>(
      argv[1], false /* compressed */, false /* symmetric*/, false /* binary */,
      false /* mmap */);
  // NOTE: The "latest departure time" algo actually only works correctly if
  // edges are reversed, which is a crucial detail that seems to have been left
  // out of the "Path Problems in Temporal Graphs".
  G.transpose();
  t0.stop();

  // Create temporal graph PST index from Ligra CSR.
  std::cerr << std::endl << "Building Temporal Graph..." << std::endl;
  t1.start();
  TemporalGraphV2 t_graph(G);
  t1.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << t_graph.NumVertices() << std::endl;
  std::cerr << "num_edges=" << t_graph.NumEdges() << std::endl;
  std::cerr << "num_target_vertices=" << target_vertices.size() << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  // Throaway run to warm up caches.
  for (size_t i = 0; i < target_vertices.size(); i++) {
    uint64_t target_vertex_id = target_vertices[i];
    Compute(t_graph, G, target_vertex_id, start_time, end_time);
  }

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds
            << " rounds of TemporalPath (Latest Departure)..." << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    // Timer includes time it takes to run over all input target vertices.
    for (size_t i = 0; i < target_vertices.size(); i++) {
      uint64_t target_vertex_id = target_vertices[i];
      Compute(t_graph, G, target_vertex_id, start_time, end_time);
    }
    nextTime("runtime");
  }

  G.del();

  return 0;
}
