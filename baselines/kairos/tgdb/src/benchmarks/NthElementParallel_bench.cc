#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <algorithm>
#include <list>
#include <parallel/algorithm>
#include <vector>

#include "benchmark/benchmark.h"

namespace core {

// Comparison functor for std::nth_element.
static bool CmpByY_STD(const UI64Interval& lhs, const UI64Interval& rhs) {
  return lhs.Y() < rhs.Y();
}

// Serial implementation of std::nth_element.
static void BM_NthElementParallelSTDSerial(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  size_t mid_idx = intervals.size() / 2;
  for (auto _ : state) {
    benchmark::DoNotOptimize(intervals);
    benchmark::DoNotOptimize(mid_idx);
    std::nth_element(intervals.begin(), intervals.begin() + mid_idx,
                     intervals.end(), CmpByY_STD);
  }
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_NthElementParallelSTDSerial)
    ->RangeMultiplier(2)
    ->Range(2 << 10, 2 << 25)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// GNU parallel version of std::nth_element.
static void BM_NthElementParallelGNU(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  size_t mid_idx = intervals.size() / 2;
  for (auto _ : state) {
    benchmark::DoNotOptimize(intervals);
    benchmark::DoNotOptimize(mid_idx);
    __gnu_parallel::nth_element(intervals.begin(), intervals.begin() + mid_idx,
                                intervals.end(), CmpByY_STD);
  }
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_NthElementParallelGNU)
    ->RangeMultiplier(2)
    ->Range(2 << 10, 2 << 25)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
