#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <list>
#include <vector>

#include "benchmark/benchmark.h"

namespace core {

// Compare by Y dimension,as this is what we're using for the BST dimension.
static bool cmp_by_y(const UI64Interval& i, const UI64Interval& j) {
  return i.Y() < j.Y();
}

// Vary both number of intervals as well as query window size.
static void CustomArguments(benchmark::internal::Benchmark* b) {
  for (int n = benchmarks::kBMRangeLower * 100;
       n <= (benchmarks::kBMRangeUpper * 10);
       n *= benchmarks::kBMRangeMultiplier) {
    for (int window_size = 1; window_size <= 10; ++window_size) {
      b->Args({n, window_size});
    }
  }
}

// Generic benchmark template.
static void BM(benchmark::State& state, const std::string& bench_name) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Build tree.
  PST<UI64Interval> pst(intervals);

  size_t window_size = state.range(1);
  size_t pct_begin = 100 - window_size;
  size_t pos = size_t(float(pct_begin) * (intervals.size() / 100.0));
  auto pctile = intervals.begin() + pos;
  std::nth_element(intervals.begin(), pctile, intervals.end(), cmp_by_y);
  //  std::cerr << "n=" << intervals.size() << ", pos=" << pos << ", " <<
  //  pct_begin
  //            << "th=" << intervals[pos] << std::endl;

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    size_t size = state.range(0);
    size_t max_heap = size;
    size_t max_BST = size;
    size_t min_BST = intervals[pos].Y();

    std::vector<UI64Interval> results;
    benchmark::DoNotOptimize(
        results = pst.QueryParallelLocalArrays(max_heap, min_BST, max_BST));
    num_results = results.size();
  }
  state.counters["matches"] = num_results;
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}

BENCHMARK_CAPTURE(BM, BM_PSTQueryVaryingWindowSize,
                  "BM_PSTQueryVaryingWindowSize")
    ->Apply(CustomArguments)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
