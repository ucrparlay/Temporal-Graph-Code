#define WEIGHTED_TEMPORAL 1

#include <string.h>
#include <cstdlib>
#include <cstdint>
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
 * BFS.
 *
 * See: Ligra's BFS app (BFS.C).
 */
struct BFS_F {
  // Temporal version.
  time_t QueryStartTime;
  time_t QueryEndTime;
  uintE* Parents;

  BFS_F(uintE* _Parents, time_t _QueryStartTime, time_t _QueryEndTime)
      : QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime),
        Parents(_Parents) {}

  // Update.
  inline bool update(uintE s, uintE d, intE edge_weight /* unused */,
                     intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            edge_start_time, edge_end_time, QueryStartTime, QueryEndTime)) {
      return false;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    if (Parents[d] == UINT_E_MAX) {
      Parents[d] = s;
      return true;
    }

    return false;
  }

  // Atomic version of update.
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight /* unused */,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            edge_start_time, edge_end_time,QueryStartTime, QueryEndTime)) {
      return false;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    return CAS(&Parents[d], UINT_E_MAX, s);
  }

  // Checks whether vertex d has not been visited.
  inline bool cond(uintE d) {
    return Parents[d] == UINT_E_MAX;
  }

  // End time of edge arriving at vertex d.
  inline intE previousEndTime(uintE d) {
    // TODO: save earliest arrival time for pagerank.
    return QueryStartTime;
  }
};
/**
 * Runs one temporal BFS.
 *
 * When count_visited is false, the function only executes BFS and returns 0.
 * When count_visited is true, it additionally counts and returns the number
 * of visited vertices.
 */
template <class vertex>
uint64_t Compute(const core::TemporalGraphV2& t_graph,
                 graph<vertex>& GA,
                 long start_vertex_id,
                 time_t start_time,
                 time_t end_time,
                 bool count_visited = false) {
  const long n = GA.n;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  // Parents[i] == UINT_E_MAX means vertex i has not been visited.
  uintE* Parents = newA(uintE, n);

  parallel_for(long i = 0; i < n; i++) {
    Parents[i] = UINT_E_MAX;
  }

  Parents[start_vertex_id] = static_cast<uintE>(start_vertex_id);

  // Initial frontier contains only the source vertex.
  vertexSubset Frontier(n, start_vertex_id);

  while (!Frontier.isEmpty()) {
    vertexSubset output = edge_map.temporalEdgeMap(
        GA,
        Frontier,
        BFS_F(Parents, start_time, end_time),
        GA.m / 20,
        dense_forward);

    Frontier.del();
    Frontier = output;
  }

  Frontier.del();

  uint64_t visited_vertices = 0;

  // This scan is only performed during the separate statistics run,
  // so it is not included in the reported BFS runtime.
  if (count_visited) {
    for (long i = 0; i < n; i++) {
      if (Parents[i] != UINT_E_MAX) {
        visited_vertices++;
      }
    }
  }

  free(Parents);
  return visited_vertices;
}

/**** LIGRA BFS ****/

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 5) {
    std::cerr << "Usage: " << argv[0]
              << " input_file source_vertices start_time end_time"
              << std::endl;
    std::cerr << " input_file       - input temporal graph file "
                 "(Ligra format)"
              << std::endl;
    std::cerr << " source_vertices  - comma-separated source vertex IDs"
              << std::endl;
    std::cerr << " start_time       - start time of temporal path query"
              << std::endl;
    std::cerr << " end_time         - end time of temporal path query"
              << std::endl;

    return 0;
  }

  // Parse comma-separated source vertices.
  std::vector<uint64_t> source_vertices;

  char* pch = strtok(argv[2], ",");
  while (pch != nullptr) {
    source_vertices.push_back(strtoull(pch, nullptr, 10));
    pch = strtok(nullptr, ",");
  }

  if (source_vertices.empty()) {
    std::cerr
        << "Could not parse the comma-separated source vertices. Exiting."
        << std::endl;
    return 1;
  }

  // Parse temporal query window.
  const time_t start_time =
      static_cast<time_t>(strtoll(argv[3], nullptr, 10));
  const time_t end_time =
      static_cast<time_t>(strtoll(argv[4], nullptr, 10));

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl
            << "Reading input file..."
            << std::endl;

  t0.start();

  graph<symmetricVertex> G = readGraph<symmetricVertex>(
      argv[1],
      false /* compressed */,
      true  /* symmetric */,
      false /* binary */,
      false /* mmap */);

  t0.stop();

  // Create temporal graph PST index from Ligra CSR.
  std::cerr << std::endl
            << "Building Temporal Graph..."
            << std::endl;

  t1.start();
  TemporalGraphV2 t_graph(G);
  t1.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "num_source_vertices=" << source_vertices.size()
            << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;

  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");

  std::cerr << std::endl;

  // Throwaway round to warm up caches.
  for (size_t source_idx = 0;
       source_idx < source_vertices.size();
       source_idx++) {
    const uint64_t source_vertex_id = source_vertices[source_idx];

    Compute(
        t_graph,
        G,
        static_cast<long>(source_vertex_id),
        start_time,
        end_time,
        false /* count_visited */);
  }

  const int num_rounds = 3;

  std::cerr << "Running " << num_rounds
            << " rounds of BFS..."
            << std::endl;

  for (int round = 0; round < num_rounds; round++) {
    startTime();

    // Timer includes all source vertices.
    for (size_t source_idx = 0;
         source_idx < source_vertices.size();
         source_idx++) {
      const uint64_t source_vertex_id = source_vertices[source_idx];

      Compute(
          t_graph,
          G,
          static_cast<long>(source_vertex_id),
          start_time,
          end_time,
          false /* count_visited */);
    }

    nextTime("runtime");
  }

  /*
   * Run one additional unmeasured round to count visited vertices.
   *
   * Each source runs an independent BFS. If two sources visit the same
   * vertex, that vertex contributes once to each source's count.
   */
  uint64_t total_visited_vertices = 0;

  for (size_t source_idx = 0;
       source_idx < source_vertices.size();
       source_idx++) {
    const uint64_t source_vertex_id = source_vertices[source_idx];

    total_visited_vertices += Compute(
        t_graph,
        G,
        static_cast<long>(source_vertex_id),
        start_time,
        end_time,
        true /* count_visited */);
  }

  const double average_visited_vertices =
      static_cast<double>(total_visited_vertices) /
      static_cast<double>(source_vertices.size());

  std::cout << "average_visited_vertices="
            << (int)average_visited_vertices
            << std::endl;

  G.del();

  return 0;
}
int main(int argc, char* argv[]) {
    return parallel_main(argc, argv);
}