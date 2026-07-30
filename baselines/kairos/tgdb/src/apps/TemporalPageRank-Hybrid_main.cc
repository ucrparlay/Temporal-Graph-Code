#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>
#include <vector>
#include "math.h"

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

// Global timers.
timer t0, t1;

/**** LIGRA app start ****/
/**
 * TemporalPageRank.
 *
 * See: Ligra's PageRank app (PageRank.C).
 */

template <class vertex>
struct PR_F {
  // Temporal version.
  time_t QueryStartTime;
  time_t QueryEndTime;
  double *p_curr, *p_next;
  vertex* V;

  PR_F(double* _p_curr, double* _p_next, vertex* _V, time_t _QueryStartTime,
       time_t _QueryEndTime)
      : p_curr(_p_curr),
        p_next(_p_next),
        V(_V),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}

  // update function applies PageRank equation
  inline bool update(uintE s, uintE d, intE edge_weight, intE edge_start_time,
                     intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    p_next[d] += p_curr[s] / V[s].getOutDegree();
    return true;
  }

  // atomic Update
  inline bool updateAtomic(uintE s, uintE d, intE edge_weight,
                           intE edge_start_time, intE edge_end_time) {
    if (!core::ordering_predicates::Contains<intE>()(
            QueryStartTime, QueryEndTime, edge_start_time, edge_end_time)) {
      return 0;
    }

    // TODO: enforce additional temporal predicate constraints, such as
    // SUCCEEDS.
    writeAdd(&p_next[d], p_curr[s] / V[s].getOutDegree());
    return true;
  }
  inline bool cond(intT d) { return cond_true(d); }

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

// vertex map function to update its p value according to PageRank equation
struct PR_Vertex_F {
  double damping;
  double addedConstant;
  double* p_curr;
  double* p_next;
  PR_Vertex_F(double* _p_curr, double* _p_next, double _damping, intE n)
      : p_curr(_p_curr),
        p_next(_p_next),
        damping(_damping),
        addedConstant((1 - _damping) * (1 / (double)n)) {}
  inline bool operator()(uintE i) {
    p_next[i] = damping * p_next[i] + addedConstant;
    return 1;
  }
};

// resets p
struct PR_Vertex_Reset {
  double* p_curr;
  PR_Vertex_Reset(double* _p_curr) : p_curr(_p_curr) {}
  inline bool operator()(uintE i) {
    p_curr[i] = 0.0;
    return 1;
  }
};

template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph, graph<vertex>& GA,
             long maxIters /* 100 is a good default */, time_t start_time,
             time_t end_time) {
  const intE n = GA.n;
  const double damping = 0.85, epsilon = 0.0000001;
  auto edge_map = temporal_ligra::TemporalEdgeMapV2(t_graph);

  double one_over_n = 1 / (double)n;
  double* p_curr = newA(double, n);
  { parallel_for(long i = 0; i < n; i++) p_curr[i] = one_over_n; }
  double* p_next = newA(double, n);
  { parallel_for(long i = 0; i < n; i++) p_next[i] = 0; }  // 0 if unchanged
  bool* frontier = newA(bool, n);
  { parallel_for(long i = 0; i < n; i++) frontier[i] = 1; }

  vertexSubset Frontier(n, n, frontier);

  long iter = 0;
  while (iter++ < maxIters) {
    edge_map.temporalEdgeMap(
        GA, Frontier, PR_F<vertex>(p_curr, p_next, GA.V, start_time, end_time),
        0, no_output);
    vertexMap(Frontier, PR_Vertex_F(p_curr, p_next, damping, n));
    // compute L1-norm between p_curr and p_next
    {
      parallel_for(long i = 0; i < n; i++) {
        p_curr[i] = fabs(p_curr[i] - p_next[i]);
      }
    }
    double L1_norm = pbbs::sequence::plusReduce(p_curr, n);
    if (L1_norm < epsilon) break;
    // reset p_curr
    vertexMap(Frontier, PR_Vertex_Reset(p_curr));
    swap(p_curr, p_next);
  }
  Frontier.del();
  free(p_curr);
  free(p_next);
}

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 5) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    std::cerr << " max_iters     - number of maximum PageRank iterations "
                 "(e.g., 100)\n";

    // Args needed for temporal version.
    std::cerr << " start_time    - start time of temporal PageRank"
              << std::endl;
    std::cerr << " end_time      - end time of temporal PageRank" << std::endl;

    return 0;
  }

  long max_iters = strtoll(argv[2], NULL, 10);
  if (max_iters <= 0) {
    std::cerr << "Invalid max_iters provided. Defaulting to 100." << std::endl;
    max_iters = 100;
  }

  // Args needed for temporal centrality.
  time_t start_time = (time_t)strtoll(argv[3], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[4], NULL, 10);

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
  std::cerr << "max_iters=" << max_iters << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << "timing:" << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  t1.reportTotal("creation_time-tgraph");
  std::cerr << std::endl;

  // Throwaway run to warm up caches.
  Compute(t_graph, G, max_iters, start_time, end_time);

  int num_rounds = 3;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of PageRank..."
            << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(t_graph, G, max_iters, start_time, end_time);
    nextTime("runtime");
  }

  G.del();

  return 0;
}
