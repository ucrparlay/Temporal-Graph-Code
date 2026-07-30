#include <cstdlib>
#include <iostream>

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

int parallel_main(int argc, char* argv[]) {
  if (argc != 2) {
    std::cerr << "Usage: " << argv[0];
    std::cerr << " input_file " << std::endl;
    std::cerr << " input_file    - input temporal graph file (Ligra format)"
              << std::endl;

    return 0;
  }

  std::cerr << std::endl << "Reading input file..." << std::endl;
  graph<asymmetricVertex> G = readGraph<asymmetricVertex>(
      argv[1], false /* compressed */, false /* symmetric*/, false /* binary */,
      false /* mmap */);

  struct intGT {
    bool operator()(uintT a, uintT b) { return a > b; };
  };

  auto m = G.n;
  auto out_degrees = array_imap<uintT>(m);
  // out-degrees
  granular_for(i, 0, m, (m > 2000), {
    asymmetricVertex u = G.V[i];
    auto d = u.getOutDegree();
    out_degrees[i] = d;
  });
  uintT max_outdeg =
      pbbs::sequence::reduce(out_degrees.s, m, utils::maxF<uintT>());
  sampleSort(out_degrees.s, m, intGT());
  auto median_outdeg = out_degrees[m / 2];
  long outdeg_sum = pbbs::scan_add(out_degrees, out_degrees);
  auto avg_outdeg = outdeg_sum / G.n;

  // in-degrees
  auto in_degrees = array_imap<uintT>(m);
  granular_for(i, 0, m, (m > 2000), {
    asymmetricVertex u = G.V[i];
    auto d = u.getInDegree();
    in_degrees[i] = d;
  });
  uintT max_indeg =
      pbbs::sequence::reduce(in_degrees.s, m, utils::maxF<uintT>());
  sampleSort(in_degrees.s, m, intGT());
  auto median_indeg = in_degrees[m / 2];
  long indeg_sum = pbbs::scan_add(in_degrees, in_degrees);
  auto avg_indeg = indeg_sum / G.n;

  std::cerr << std::endl;
  std::cerr << "num_vertices=" << G.n << std::endl;
  std::cerr << "num_edges=" << G.m << std::endl;
  std::cerr << "max_outdeg=" << max_outdeg << std::endl;
  std::cerr << "max_indeg=" << max_indeg << std::endl;
  std::cerr << "avg_outdeg=" << avg_outdeg << std::endl;
  std::cerr << "avg_indeg=" << avg_indeg << std::endl;
  std::cerr << "median_outdeg=" << median_outdeg << std::endl;
  std::cerr << "median_indeg=" << median_indeg << std::endl;

  std::cerr << std::endl;

  G.del();

  return 0;
}
