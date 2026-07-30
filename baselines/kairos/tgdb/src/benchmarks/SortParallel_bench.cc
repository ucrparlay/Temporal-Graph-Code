#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <algorithm>
#include <list>
#include <parallel/algorithm>
#include <vector>

#include "benchmark/benchmark.h"
#include "pbbs/common/sampleSort.h"

namespace core {

// Used by pbbs::sampleSort.
struct SortByX_PBBS {
  bool operator()(const UI64Interval& lhs, const UI64Interval& rhs) {
    return lhs.X() < rhs.X();
  }
};

// Used by std::sort.
static bool SortByX_STD(const UI64Interval& lhs, const UI64Interval& rhs) {
  return lhs.X() < rhs.X();
}

// Parallel sort using PBBS implementation.
static void BM_SortParallelPBBS(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  for (auto _ : state) {
    benchmark::DoNotOptimize(intervals);
    sampleSort(intervals.data(), intervals.size(), SortByX_PBBS());
  }
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_SortParallelPBBS)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Parallel sort using PBBS implementation.
static void BM_SortParallelSTDSerial(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  for (auto _ : state) {
    benchmark::DoNotOptimize(intervals);
    std::sort(intervals.begin(), intervals.end(), SortByX_STD);
  }
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_SortParallelSTDSerial)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Parallel sort using PBBS implementation.
static void BM_SortParallelGNU(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  for (auto _ : state) {
    benchmark::DoNotOptimize(intervals);
    __gnu_parallel::sort(intervals.begin(), intervals.end(), SortByX_STD);
  }
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_SortParallelGNU)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
