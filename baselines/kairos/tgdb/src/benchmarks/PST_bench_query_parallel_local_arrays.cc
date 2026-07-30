#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <list>
#include <vector>

#include "benchmark/benchmark.h"

namespace core {

// Query intervals that fall within upper half of tree, with a 2D box
// (unbounded on x-coordinate) as (-INF,size]x[size/2,(size/2)+5],
// roughly [5/(#intervals)]% of the tree.
// For best measurements, state.range(0) > 10.
static void BM_PSTQueryParallelLocalArraysYSmall(benchmark::State& state) {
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
    size_t max_BST = (size / 2) + 5;
    size_t min_BST = size / 2;
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(
        results = pst.QueryParallelLocalArrays(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryParallelLocalArraysYSmall)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower * 100, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query intervals that fall within upper half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[size/2,size]
static void BM_PSTQueryParallelLocalArraysUpperHalf(benchmark::State& state) {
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
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(
        results = pst.QueryParallelLocalArrays(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryParallelLocalArraysUpperHalf)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower * 100, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query intervals that fall within lower half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[0,size/2]
static void BM_PSTQueryParallelLocalArraysLowerHalf(benchmark::State& state) {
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
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(
        results = pst.QueryParallelLocalArrays(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryParallelLocalArraysLowerHalf)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower * 100, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query all intervals, using a 2D box (unbounded on x-coordinate) as
// (-INF,size]x[0,size]
static void BM_PSTQueryParallelLocalArraysAllElements(
    benchmark::State& state) {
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
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(
        results = pst.QueryParallelLocalArrays(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryParallelLocalArraysAllElements)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower * 100, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
