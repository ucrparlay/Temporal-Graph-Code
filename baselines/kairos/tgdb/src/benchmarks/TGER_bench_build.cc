#include "benchmarks/BenchConstants.h"
#include "core/TGER.h"
#include "core/TemporalEdge.h"

#include "benchmark/benchmark.h"

namespace core {

using TGERType = TGER<1 /* heap */, 2 /* BST */, TEdgeSlice>;

// Vary both number of intervals as well as number of elements per leaf.
static void CustomArguments(benchmark::internal::Benchmark* b) {
  for (int n = benchmarks::kBMRangeLower; n <= (benchmarks::kBMRangeUpper * 10);
       n *= benchmarks::kBMRangeMultiplier) {
    for (int elems_per_leaf = 1; elems_per_leaf <= 2048; elems_per_leaf *= 2) {
      b->Args({n, elems_per_leaf});
    }
  }
}

// Build TGER.
static void BM_TGERBuild(benchmark::State& state) {
  using TEdgeSlice = core::WghTemporalEdgeTupleSlice;

  // Initialize input t_edges.
  std::vector<TEdgeSlice> t_edges;
  t_edges.reserve(state.range(0));

  // i = vertex
  // i = start_time
  // i + 2 = end_time
  // i * 10 = weight
  for (int i = 0; i < state.range(0); ++i) {
    t_edges.push_back(TEdgeSlice{i, i, i + 2, i * 10});
  }
  int elems_per_leaf = state.range(1);

  // Timer starts here.
  for (auto _ : state) {
    benchmark::DoNotOptimize(TGERType(t_edges.data(), t_edges.size(),
                                      HeapType::kMinHeap, std::nullopt,
                                      elems_per_leaf));
  }
  state.SetItemsProcessed(state.iterations() * state.range(0));
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_TGERBuild)
    ->Apply(CustomArguments)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
