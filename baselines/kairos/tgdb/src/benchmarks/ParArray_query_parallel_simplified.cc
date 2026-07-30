#include <iostream>
#include <tuple>
#include <vector>

#include "core/TGER.h"  // just for "BST_FIELD" and "HEAP_FIELD
#include "core/TemporalEdge.h"
#include "core/TuningConstants.h"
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

// We simulate a 3-sided query over a parallel array so that we can compare
// against queries over TGER index.
void QueryHelper(TEdgeSlice* v, long n, std::vector<TEdgeSlice>** results_table,
                 Timestamp max_heap, Timestamp min_BST, Timestamp max_BST) {
  granular_for(i, 0, n, (n > kTuningGrainSize), {
    if (TGERType::HeapField(v[i]) <= max_heap &&
        TGERType::BSTField(v[i]) >= min_BST &&
        TGERType::BSTField(v[i]) <= max_BST) {
      results_table[__cilkrts_get_worker_number()]->push_back(v[i]);
    }
  });
}

std::vector<TEdgeSlice> Query(TEdgeSlice* v, long n, Timestamp max_heap,
                              Timestamp min_BST, Timestamp max_BST) {
  size_t num_partitions = __cilkrts_get_nworkers();
  std::vector<TEdgeSlice>** results_table =
      newA(std::vector<TEdgeSlice>*, num_partitions);

  // For better load balancing amongst the number of specified workers.
  for (size_t i = 0; i < num_partitions; i++) {
    results_table[i] = new std::vector<TEdgeSlice>();
  }

  QueryHelper(v, n, results_table, max_heap, min_BST, max_BST);

  // Merge results and return single vector: version with prefix sum.
  size_t* offsets = newA(size_t, num_partitions);

  // For better load balancing amongst the number of specified workers.
  for (size_t i = 0; i < num_partitions; i++) {
    offsets[i] = results_table[i]->size();
  }

  // Build prefix sums.
  long int num_results = pbbs::sequence::plusReduce(offsets, num_partitions);
  pbbs::sequence::plusScan(offsets, offsets, num_partitions);
  std::vector<TEdgeSlice> results(
      num_results);  // FIXME: expensive init (use newA instead?)

  // For better load balancing amongst the number of specified workers.
  for (size_t i = 0; i < num_partitions; i++) {
    std::vector<TEdgeSlice>& v = *results_table[i];
    auto m = v.size();
    granular_for(j, 0, m, (m > kTuningGrainSize),
                 { results[offsets[i] + j] = v[j]; });
  }

  // For better load balancing amongst the number of specified workers.
  for (size_t i = 0; i < num_partitions; i++) {
    delete results_table[i];
  }
  free(results_table);

  return results;
}

int main() {
  size_t runs = 100;  // 100 runs per query

  for (long int n = 10000; n < 1000000001; n *= 10) {
    TEdgeSlice* v = newA(TEdgeSlice, n);
    cilk_for(long int i = 0; i < n; i++) {
      v[i] = TEdgeSlice{i /* vtx */, i + 1 /* wgh */, i + 2 /* st */,
                        i + 3 /* et */};
    }

    long int max_val = n + 3;  // as per edges created above

    // query window size as a percentile of most recent end times (?)
    for (size_t ws = 1; ws <= 10; ws++) {
      size_t pct_begin = 100 - ws;
      long int pos = (long int)(float(pct_begin) * (n / 100.0));
      std::nth_element(v, v + pos, v + n, CmpHeap);  // or CmpBST

      // varying percentile for BST field, retrieving Most Recent
      // (right portion of the tree)
      long int max_heap = max_val;
      long int min_BST = TGERType::BSTField(v[pos]);
      long int max_BST = max_val;

      /*
            // varying percentile for heap field, retrieving Least Recent
            // (top portion of the tree)
            long int max_heap = max_val - TGERType::HeapField(v[pos]);
            long int min_BST = 0;
            long int max_BST = max_val;
      */
      std::vector<TEdgeSlice> results;

      // Run once to remove caching effects.
      results = Query(v, n, max_heap, min_BST, max_BST);
      std::cerr << "printing throwaway run results: " << results.size()
                << std::endl;

      query_t.start();
      for (size_t i = 0; i < runs; i++) {
        results = Query(v, n, max_heap, min_BST, max_BST);
      }
      query_t.stop();

      // Report timings (resets timer).
      std::cerr << "n=" << n << std::endl;
      std::cerr << "window_size=" << ws << std::endl;
      std::cerr << "#results=" << results.size() << std::endl;
      query_t.reportTotal("query_time_secs");
      std::cerr << std::endl;
    }

    free(v);
  }

  return 0;
}
