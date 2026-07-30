#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include "benchmark/benchmark.h"

namespace core {

// Build PST.
static void BM_PSTBuild(benchmark::State& state) {
  // Initialize input intervals.
  std::vector<UI64Interval> intervals;
  intervals.reserve(state.range(0));
  for (int i = 0; i < state.range(0); ++i) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // Timer starts here.
  for (auto _ : state) {
    benchmark::DoNotOptimize(PST<UI64Interval>(intervals));
  }
  state.SetItemsProcessed(state.iterations() * state.range(0));
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTBuild)
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper * 10)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
