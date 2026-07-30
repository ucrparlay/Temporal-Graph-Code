#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <list>
#include <vector>

#include "benchmark/benchmark.h"

namespace core {

// Query intervals that fall within upper half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[siz:e/2,size]
static void BM_PSTQueryUpperHalfMultithreaded(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  if (state.thread_index == 0) {
    // Setup code here.
  }

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t size = state.range(0);
    size_t max_heap = size;
    size_t max_BST = size + 2;
    size_t min_BST = max_BST / 2;

    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  if (state.thread_index == 0) {
    // Teardown code here.
  }

  state.counters["matches"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
// Single-threaded.
BENCHMARK(BM_PSTQueryUpperHalfMultithreaded)
    ->Threads(1)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 2 threads.
BENCHMARK(BM_PSTQueryUpperHalfMultithreaded)
    ->Threads(2)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 4 threads.
BENCHMARK(BM_PSTQueryUpperHalfMultithreaded)
    ->Threads(4)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query intervals that fall within lower half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[0,size/2]
static void BM_PSTQueryLowerHalfMultithreaded(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  if (state.thread_index == 0) {
    // Setup code here.
  }

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t size = state.range(0);
    size_t max_heap = size;
    size_t min_BST = 0u;
    size_t max_BST = (size + 2) / 2;
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  if (state.thread_index == 0) {
    // Teardown code here.
  }

  state.counters["matches"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
// Single-threaded.
BENCHMARK(BM_PSTQueryLowerHalfMultithreaded)
    ->Threads(1)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 2 threads.
BENCHMARK(BM_PSTQueryLowerHalfMultithreaded)
    ->Threads(2)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 4 threads.
BENCHMARK(BM_PSTQueryLowerHalfMultithreaded)
    ->Threads(4)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query all intervals, using a 2D box (unbounded on x-coordinate) as
// (-INF,size]x[0,size]
static void BM_PSTQueryAllElementsMultithreaded(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  if (state.thread_index == 0) {
    // Setup code here.
  }

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t max_heap = state.range(0);
    size_t min_BST = 0u;
    size_t max_BST = state.range(0) + 2;
    //    std::list<UI64Interval> results;
    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(results = pst.Query(max_heap, min_BST, max_BST));

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  if (state.thread_index == 0) {
    // Teardown code here.
  }

  state.counters["matches"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
// Single-threaded.
BENCHMARK(BM_PSTQueryAllElementsMultithreaded)
    ->Threads(1)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 2 threads.
BENCHMARK(BM_PSTQueryAllElementsMultithreaded)
    ->Threads(2)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 4 threads.
BENCHMARK(BM_PSTQueryAllElementsMultithreaded)
    ->Threads(4)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
