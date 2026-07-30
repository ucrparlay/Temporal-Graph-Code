#include "benchmarks/BenchConstants.h"

#include <iostream>
#include <vector>

#include "benchmark/benchmark.h"

namespace core {

// Using 5x higher range than PST benchmarks so that we can get enough activity
// here.
const int kBMMemGrowthUpperRange = 500000000;

static void BM_MemGrowthMultithreaded(benchmark::State& state) {
  // Initialize input numbers.
  std::vector<uint64_t> numbers;
  size_t num_items = state.range(0);

  numbers.reserve(num_items);
  for (int i = 0; i < num_items; ++i) {
    numbers.push_back(i);
  }

  if (state.thread_index == 0) {
    // Setup code here.
  }

  // Timer starts here.
  size_t num_results = 0;
  for (auto _ : state) {
    std::vector<uint64_t> results;
    results.reserve(num_items);

    // It doesn't matter what we're adding, just creating some load.
    for (size_t i = 0; i < num_items; i++) {
      results.push_back(i);
    }

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  state.counters["#items"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  //  state.counters["matches"] =
  //      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);

  if (state.thread_index == 0) {
    // Teardown code here.
  }

  state.SetItemsProcessed(state.iterations() * num_items);
  state.SetComplexityN(num_items);
}

// 1 thread, UseRealTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(1)
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);
// 1 thread, MeasureProcessCPUTime
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(1)
    ->MeasureProcessCPUTime()
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 2 threads, UseRealTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(2)
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);
// 2 threads, MeasureProcessCPUTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(2)
    ->MeasureProcessCPUTime()
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 4 threads, UseRealTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(4)
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);
// 4 threads, MeasureProcessCPUTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(4)
    ->MeasureProcessCPUTime()
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// 8 threads, UseRealTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(8)
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);
// 8 threads, MeasureProcessCPUTime()
BENCHMARK(BM_MemGrowthMultithreaded)
    //    ->Iterations(1)
    ->Threads(8)
    ->MeasureProcessCPUTime()
    ->UseRealTime()
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, kBMMemGrowthUpperRange)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
