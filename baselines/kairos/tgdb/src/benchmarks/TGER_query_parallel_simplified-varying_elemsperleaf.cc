#include <iostream>
#include <tuple>
#include <vector>

#include "core/TGER.h"
#include "core/TemporalEdge.h"
#include "core/util.h"  // to print tuples

#include "pbbs/common/gettime.h"
#include "pbbs/common/sequence.h"

timer query_t;

// for util.h functions
using namespace core;

using TGERType = TGER<1 /* heap */, 2 /* BST */, TEdgeSlice>;

static bool CmpHeap(const TEdgeSlice& lhs, const TEdgeSlice& rhs) {
  return TGERType::HeapField(lhs) < TGERType::HeapField(rhs);
}

static bool CmpBST(const TEdgeSlice& lhs, const TEdgeSlice& rhs) {
  return TGERType::BSTField(lhs) < TGERType::BSTField(rhs);
}

int main() {
  int runs = 100;         // 100 runs per query
  int max_n = 100000000;  // 100M
  int max_elems_per_leaf = 8192;

  for (int n = 10000; n <= max_n; n *= 10) {
    for (int e = 1; e <= max_elems_per_leaf; e *= 4) {
      // Allocate and initialize array of edges.
      TEdgeSlice* v = newA(TEdgeSlice, n);
      cilk_for(int i = 0; i < n; i++) {
        v[i] = TEdgeSlice{i, i + 1, i + 2, i + 3};
      }

      TGERType tree(v, n, HeapType::kMinHeap, std::nullopt, e);
      int max_val = n + 3;  // as per edges created above

      // query window size as a percentile of most recent end times (?)
      for (size_t ws = 1; ws <= 10; ws++) {
        size_t pct_begin = 100 - ws;
        int pos = (int)(float(pct_begin) * (n / 100.0));
        std::nth_element(v, v + pos, v + n, CmpHeap);  // or CmpBST

        // varying percentile for BST field, retrieving Most Recent
        // (right portion of the tree)
        int max_heap = max_val;
        int min_BST = TGERType::BSTField(v[pos]);
        int max_BST = max_val;

        /*
              // varying percentile for heap field, retrieving Least Recent
              // (top portion of the tree)
              int max_heap = max_val - TGER::HeapField(v[pos]);
              int min_BST = 0;
              int max_BST = max_val;
        */
        std::vector<TEdgeSlice> results;

        // Run once to remove caching effects.
        results = tree.QueryParallelLocalArrays(max_heap, min_BST, max_BST);
        std::cerr << "printing throwaway results (caching): " << results.size()
                  << std::endl;

        query_t.start();
        for (size_t i = 0; i < runs; i++) {
          results = tree.QueryParallelLocalArrays(max_heap, min_BST, max_BST);
        }
        query_t.stop();

        // Report timings (resets timer).
        std::cerr << "idx_size=" << tree.Size() << std::endl;
        std::cerr << "window_size=" << ws << std::endl;
        std::cerr << "elems_per_leaf=" << e << std::endl;
        std::cerr << "balance_factor=" << tree.BalanceFactor() << std::endl;
        std::cerr << "height=" << tree.Height() << std::endl;
        std::cerr << "#results=" << results.size() << std::endl;
        query_t.reportTotal("runtime");
        std::cerr << std::endl;
      }

      free(v);
    }
  }

  return 0;
}
