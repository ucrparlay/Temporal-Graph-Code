#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include "benchmark/benchmark.h"

namespace core {

// Query intervals that fall within upper half of tree, with a 2D box (unbounded
// on x-coordinate) as (-INF,size]x[size/2,size]
static void BM_PSTQueryUpperHalf(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t size = state.range(0);
    size_t max_heap = size;
    size_t max_BST = size + 2;
    size_t min_BST = max_BST / 2;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryUpperHalf)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query intervals that fall within lower half of tree, with a 2D box (unbounded
// on x-coordinate) as (-INF,size]x[0,size/2]
static void BM_PSTQueryLowerHalf(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t size = state.range(0);
    size_t max_heap = size;
    size_t min_BST = 0u;
    size_t max_BST = (size + 2) / 2;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryLowerHalf)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query all intervals, using a 2D box (unbounded on x-coordinate) as
// (-INF,size]x[0,size]
static void BM_PSTQueryAllElements(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t max_heap = state.range(0);
    size_t min_BST = 0u;
    size_t max_BST = state.range(0) + 2;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryAllElements)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
