#include <iostream>
#include <tuple>
#include <vector>

#include "core/TGER.h"
#include "core/TemporalEdge.h"
#include "core/util.h"  // to print tuples

#include "pbbs/common/gettime.h"
#include "pbbs/common/sequence.h"

timer build_t;

// for util.h functions
using namespace core;

using TGERType = TGER<1 /* heap */, 2 /* BST */, TEdgeSlice>;

int main() {
  using TEdgeSlice = core::WghTemporalEdgeTupleSlice;
  int max_n = 100000000;  // 100M
  int max_elems_per_leaf = 8192;

  for (int n = 1000; n <= max_n; n *= 10) {
    for (int e = 1; e <= max_elems_per_leaf; e *= 4) {
      // Allocate and initialize array of edges.
      TEdgeSlice* v = newA(TEdgeSlice, n);
      cilk_for(int i = 0; i < n; i++) {
        v[i] = TEdgeSlice{i, i + 2, i + 3, i + 4};
      }

      build_t.start();
      TGERType tree(v, n, HeapType::kMinHeap, std::nullopt, e);
      build_t.stop();

      // Report timings (resets timer).
      std::cerr << "idx_size=" << tree.Size() << std::endl;
      std::cerr << "elems_per_leaf=" << e << std::endl;
      std::cerr << "balance_factor=" << tree.BalanceFactor() << std::endl;
      std::cerr << "height=" << tree.Height() << std::endl;
      build_t.reportTotal("runtime");
      std::cerr << std::endl;

      free(v);
    }
  }
  return 0;
}
