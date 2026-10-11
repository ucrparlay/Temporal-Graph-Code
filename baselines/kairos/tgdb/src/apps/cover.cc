#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <cstdint>
#include <iostream>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"

#include "pbbs/common/gettime.h"
#include "ligra/ligra_app.h"

// Global timers.
timer t0, t1;

/*
 * Full-graph temporal edge filtering benchmark.
 *
 * For every vertex u:
 *
 *   1. If Kairos decides to use its temporal index:
 *        QueryOutgoingEdges(u, ...)
 *
 *   2. Otherwise:
 *        scan the CSR adjacency list directly.
 *
 *
 * Each source vertex writes only to per_vertex_count[u],
 * therefore there is no race.
 */
template <class vertex>
void FilterAllEdges(
    const core::TemporalGraphV2& t_graph,
    graph<vertex>& G,
    time_t query_start_time,
    time_t query_end_time,
    uint64_t* per_vertex_count) {

  const long n = G.n;
  vertex* V = G.V;

  cilk_for(long u = 0; u < n; u++) {
    uint64_t local_count = 0;

    vertex vert = V[u];
    const uintE degree = vert.getOutDegree();

    const bool use_index =
        degree >= t_graph.MinDegreeCutoff() &&
        t_graph.ShouldUseOutIndex(
            u,
            query_start_time,
            query_end_time);

    if (use_index) {
      auto out_edges =
          t_graph.QueryOutgoingEdges(
              u,
              query_start_time,
              query_end_time,
              1999999999);

      for (size_t j = 0; j < out_edges.size(); j++) {
        auto interval = out_edges[j];

        const core::Timestamp edge_start_time =
            core::StartTime(interval);

        const core::Timestamp edge_end_time =
            core::EndTime(interval);

        if (core::ordering_predicates::Contains<intE>()(
                edge_start_time,
                edge_end_time,
                query_start_time,
                query_end_time)) {
          local_count++;
        }
      }

    } else {
      for (uintE j = 0; j < degree; j++) {
        const intE edge_start_time =
            vert.getOutStartTime(j);

        const intE edge_end_time =
            vert.getOutEndTime(j);

        if (core::ordering_predicates::Contains<intE>()(
                edge_start_time,
                edge_end_time,
                query_start_time,
                query_end_time)) {
          local_count++;
        }
      }
    }

    per_vertex_count[u] = local_count;
  }
}


uint64_t SumFilteredEdges(
    const uint64_t* per_vertex_count,
    long n) {

  uint64_t total = 0;

  for (long i = 0; i < n; i++) {
    total += per_vertex_count[i];
  }

  return total;
}


int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 4) {
    std::cerr
        << "Usage: "
        << argv[0]
        << " input_file start_time end_time"
        << std::endl;

    std::cerr
        << " input_file  - input temporal graph file (Ligra format)"
        << std::endl;

    std::cerr
        << " start_time  - query start time"
        << std::endl;

    std::cerr
        << " end_time    - query end time"
        << std::endl;

    return 0;
  }


  const time_t start_time =
      static_cast<time_t>(
          strtoll(argv[2], nullptr, 10));

  const time_t end_time =
      static_cast<time_t>(
          strtoll(argv[3], nullptr, 10));


  std::cerr
      << "\nReading input file..."
      << std::endl;

  t0.start();

  graph<symmetricVertex> G =
      readGraph<symmetricVertex>(
          argv[1],
          false,  // compressed
          true,   // symmetric
          false,  // binary
          false   // mmap
      );

  t0.stop();


  std::cerr
      << "\nBuilding Temporal Graph..."
      << std::endl;

  t1.start();

  TemporalGraphV2 t_graph(G);

  t1.stop();

  std::cerr << "\n";

  std::cerr
      << "num_vertices="
      << G.n
      << std::endl;

  std::cerr
      << "num_edges="
      << G.m
      << std::endl;

  std::cerr
      << "start_time="
      << start_time
      << std::endl;

  std::cerr
      << "end_time="
      << end_time
      << std::endl;

  std::cerr
      << "min_degree_cutoff="
      << t_graph.MinDegreeCutoff()
      << std::endl;

  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");


  uint64_t* per_vertex_count =
      newA(uint64_t, G.n);

  parallel_for(long i = 0; i < G.n; i++) {
    per_vertex_count[i] = 0;
  }

  std::cerr
      << "\nWarm-up full graph filtering..."
      << std::endl;

  FilterAllEdges(
      t_graph,
      G,
      start_time,
      end_time,
      per_vertex_count);


  const int num_rounds = 3;

  std::cerr
      << "Running "
      << num_rounds
      << " rounds..."
      << std::endl;

  for (int round = 0;
       round < num_rounds;
       round++) {

    startTime();

    FilterAllEdges(
        t_graph,
        G,
        start_time,
        end_time,
        per_vertex_count);

    nextTime("runtime");
  }

  const uint64_t filtered_edges =
      SumFilteredEdges(
          per_vertex_count,
          G.n);

  const double selectivity =
      G.m == 0
          ? 0.0
          : static_cast<double>(filtered_edges) /
                static_cast<double>(G.m);

  std::cout
      << "filtered_edges="
      << filtered_edges
      << std::endl;

  std::cout
      << "original_edges="
      << static_cast<uint64_t>(G.m)
      << std::endl;

  std::cout
      << "selectivity="
      << selectivity
      << std::endl;

  free(per_vertex_count);

  G.del();

  return 0;
}
int main(int argc, char* argv[]) {
    return parallel_main(argc, argv);
}