#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>
#include <vector>

// clang-format off
//
// include order matters here; need to remove pbbs and use just ligra
#include "pbbs/common/gettime.h"
#include "pbbs/common/sampleSort.h"
#include "pbbs/common/sequence.h"
#include "ligra/vertex.h"  // needed to remove ambiguity from ::sequence
#include "ligra/bucket.h"
#include "ligra/edgeMapReduce.h"
#include "ligra/index_map.h"
#include "ligra/ligra_app.h"
// clang-format on

// Global timers.
timer t0, t1;

template <class vertex>
array_imap<uintE> TemporalKCoreBucketing(graph<vertex>& GA,
                                         time_t start_time /* unused*/,
                                         time_t end_time /* unused */,
                                         size_t num_buckets) {
  const size_t n = GA.n;
  const size_t m = GA.m;

  // FIXME: here we're getting all out degrees, irrespective of temporal
  // constraints.  Should be such that we get only those matching temporal
  // constraints.
  auto D =
      array_imap<uintE>(n, [&](size_t i) { return GA.V[i].getOutDegree(); });

  // FIXME: the EdgeMap being used here is from ligra/edgeMapReduce.h
  auto em =
      EdgeMap<uintE, vertex>(GA, make_tuple(UINT_E_MAX, 0), (size_t)GA.m / 5);
  auto b = make_buckets(n, D, increasing, num_buckets);

  size_t finished = 0;
  while (finished != n) {
    auto bkt = b.next_bucket();
    auto active = bkt.identifiers;
    uintE k = bkt.id;
    finished += active.size();

    // FIXME: figure out how this apply function can be made temporal
    //
    // apply_f: (uintE ngh, E reduce_val) -> O
    auto apply_f =
        [&](const tuple<uintE, uintE>& p) -> const Maybe<tuple<uintE, uintE> > {
      uintE v = std::get<0>(p), edgesRemoved = std::get<1>(p);
      uintE deg = D.s[v];
      if (deg > k) {
        uintE new_deg = max(deg - edgesRemoved, k);
        D.s[v] = new_deg;
        uintE bkt = b.get_bucket(deg, new_deg);
        return wrap(v, bkt);
      }
      return Maybe<tuple<uintE, uintE> >();
    };

    // FIXME: how can we get access to the edge, if we're not using vanilla
    // edgemap?
    vertexSubsetData<uintE> moved =
        em.template edgeMapCount<uintE>(active, apply_f);
    b.update_buckets(moved.get_fn_repr(), moved.size());
    moved.del();
    active.del();
  }
  return D;
}

template <class vertex>
void Compute(graph<vertex>& GA, time_t start_time, time_t end_time,
             size_t num_buckets = 128) {
  auto cores = TemporalKCoreBucketing(GA, start_time, end_time, num_buckets);
  uintE mc = 0;
  for (size_t i = 0; i < GA.n; i++) {
    mc = std::max(mc, cores[i]);
  }
  cout << "### Max core: " << mc << endl;
}

int parallel_main(int argc, char* argv[]) {
  if (argc != 4) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file start_time end_time" << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;
    // Args needed for temporal version.
    std::cerr << " start_time    - start time of temporal K-Core" << std::endl;
    std::cerr << " end_time      - end time of temporal K-Core" << std::endl;
    // std::cerr << " num_buckets   - number of buckets (default 128)" <<
    // std::endl;

    return 0;
  }

  // Args needed for temporal k-core.
  time_t start_time = (time_t)strtoll(argv[2], NULL, 10);
  time_t end_time = (time_t)strtoll(argv[3], NULL, 10);
  /*
    long num_buckets = (size_t)strtoll(argv[4], NULL, 10);
    if (num_buckets != (1 << pbbs::log2_up(num_buckets))) {
      cout << "Number of buckets must be a power of two." << endl;
      exit(-1);
    }
  */
  long num_buckets = 128;  // fixed value instead of parameter

  // Read Ligra adjacency weighted temporal graph.
  std::cerr << std::endl << "Reading input file..." << std::endl;
  t0.start();
  graph<symmetricVertex> G = readGraph<symmetricVertex>(
      argv[1], false /* compressed */, true /* symmetric*/, false /* binary */,
      false /* mmap */);
  t0.stop();

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "start_time=" << start_time << std::endl;
  std::cerr << "end_time=" << end_time << std::endl;
  std::cerr << "timing:" << std::endl;
  t0.reportTotal("creation_time-ligra_csr");
  std::cerr << std::endl;

  // XXX: for faster experiments.
  int num_rounds = 1;  // 10;
  std::cerr << "Running " << num_rounds << " rounds of TemporalKCore..."
            << std::endl;

  for (int i = 0; i < num_rounds; i++) {
    startTime();
    Compute(G, start_time, end_time, num_buckets);
    nextTime("runtime");
  }

  G.del();

  return 0;
}
