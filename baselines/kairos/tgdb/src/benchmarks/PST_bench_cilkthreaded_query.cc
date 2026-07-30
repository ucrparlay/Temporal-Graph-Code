#include "benchmarks/BenchConstants.h"
#include "core/PST.h"

#include <list>
#include <vector>

#include "benchmark/benchmark.h"
#include "cilk/cilk_api.h"

namespace core {

// Query intervals that fall within upper half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[siz:e/2,size]
static void BM_PSTQueryUpperHalfCilkthreaded(benchmark::State& state) {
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
    size_t max_BST = size;
    size_t min_BST = max_BST / 2;
    /*
        std::cerr << "max_heap = " << max_heap << ", min_BST = " << min_BST
                  << ", max_BST = " << max_BST << std::endl;
    */
    // First pass to get number of results.
    size_t results_count = pst.CountResults(max_heap, min_BST, max_BST);
    std::vector<UI64Interval> results;
    results.resize(results_count);  // XXX: this constructs all objects.
    // std::cerr << "results_count = " << results_count << std::endl;

    // Partition load amongst number of workers.
    size_t num_workers = __cilkrts_get_nworkers();
    size_t step_size = (max_BST - min_BST) / num_workers;
    /*
        std::cerr << "size = " << state.range(0)
                  << ", num_workers = " << num_workers
                  << ", step_size = " << step_size << std::endl;
    */
    // Each worker takes a non-overlapping subset of the interval.
    cilk_for(size_t i = min_BST; i < max_BST; i += step_size) {
      size_t worker_id = __cilkrts_get_worker_number();
      /*
            std::cerr << "worker id = " << worker_id << ", range = [" << i <<
         ","
                      << i + step_size - 1 << "]" << std::endl;
      */
      std::vector<UI64Interval> worker_results;
      size_t lower = i;
      size_t upper = std::min(max_BST, i + step_size - 1);
      benchmark::DoNotOptimize(worker_results = pst.Query(max_heap, lower, upper));
      /*
            std::cerr << "worker id = " << worker_id << " about to add "
                      << worker_results.size() << " to results at i = " << i
                      << std::endl;
      */
      // Intentionally sequential.
      cilk_for(size_t j = 0; j < worker_results.size(); j++) {
        results[i - min_BST + j] = worker_results[j];
      }
    }

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  state.counters["matches"] = benchmark::Counter(num_results);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
// Single-threaded.
BENCHMARK(BM_PSTQueryUpperHalfCilkthreaded)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query intervals that fall within lower half of tree, with a 2D box
// (unbounded
// on x-coordinate) as (-INF,size]x[0,size/2]
static void BM_PSTQueryLowerHalfCilkthreaded(benchmark::State& state) {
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
    size_t max_BST = (size) / 2;
    /*
        std::cerr << "max_heap = " << max_heap << ", min_BST = " << min_BST
                  << ", max_BST = " << max_BST << std::endl;
    */
    // First pass to get number of results.
    size_t results_count = pst.CountResults(max_heap, min_BST, max_BST);
    std::vector<UI64Interval> results;
    results.resize(results_count);  // XXX: this constructs all objects.
    // std::cerr << "results_count = " << results_count << std::endl;

    // Partition load amongst number of workers.
    size_t num_workers = __cilkrts_get_nworkers();
    size_t step_size = (max_BST - min_BST) / num_workers;
    /*
        std::cerr << "size = " << state.range(0)
                  << ", num_workers = " << num_workers
                  << ", step_size = " << step_size << std::endl;
    */
    // Each worker takes a non-overlapping subset of the interval.
    cilk_for(size_t i = min_BST; i < max_BST; i += step_size) {
      size_t worker_id = __cilkrts_get_worker_number();
      /*
            std::cerr << "worker id = " << worker_id << ", range = [" << i <<
         ","
                      << i + step_size - 1 << "]" << std::endl;
      */
      std::vector<UI64Interval> worker_results;
      size_t lower = i;
      size_t upper = std::min(max_BST, i + step_size - 1);
      benchmark::DoNotOptimize(worker_results = pst.Query(max_heap, lower, upper));
      /*
            std::cerr << "worker id = " << worker_id << " about to add "
                      << worker_results.size() << " to results at i = " << i
                      << std::endl;
      */
      // Intentionally sequential.
      cilk_for(size_t j = 0; j < worker_results.size(); j++) {
        results[i - min_BST + j] = worker_results[j];
      }
    }

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  state.counters["matches"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryLowerHalfCilkthreaded)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

// Query all intervals, using a 2D box (unbounded on x-coordinate) as
// (-INF,size]x[0,size]
static void BM_PSTQueryAllElementsCilkthreaded(benchmark::State& state) {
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
    size_t max_BST = state.range(0);

    /*
        std::cerr << "max_heap = " << max_heap << ", min_BST = " << min_BST
                  << ", max_BST = " << max_BST << std::endl;
    */

    // First pass to get number of results.
    size_t results_count = pst.CountResults(max_heap, min_BST, max_BST);
    std::vector<UI64Interval> results;
    results.resize(results_count);  // XXX: this constructs all objects.
    // std::cerr << "results_count = " << results_count << std::endl;

    // Partition load amongst number of workers.
    size_t num_workers = __cilkrts_get_nworkers();
    size_t step_size = (max_BST - min_BST) / num_workers;
    /*
        std::cerr << "size = " << state.range(0)
                  << ", num_workers = " << num_workers
                  << ", step_size = " << step_size << std::endl;
    */

    // Each worker takes a non-overlapping subset of the interval.
    cilk_for(size_t i = min_BST; i < max_BST; i += step_size) {
      size_t worker_id = __cilkrts_get_worker_number();

      /*
            std::cerr << "worker id = " << worker_id << ", range = [" << i << ",
         "
                      << i + step_size - 1 << "]" << std::endl;
      */

      std::vector<UI64Interval> worker_results;
      size_t lower = i;
      size_t upper = std::min(max_BST, i + step_size - 1);
      benchmark::DoNotOptimize(worker_results = pst.Query(max_heap, lower, upper));

      /*
            std::cerr << "worker id = " << worker_id << " about to add "
                      << worker_results.size() << " to results at i = " << i
                      << std::endl;
      */

      // Intentionally sequential.
      cilk_for(size_t j = 0; j < worker_results.size(); j++) {
        results[i - min_BST + j] = worker_results[j];
      }
    }

    // We only record the last run as a counter outside the loop, which is ok
    // since every time the number of results will be the same.
    num_results = results.size();
  }

  state.counters["matches"] =
      benchmark::Counter(num_results, benchmark::Counter::kAvgThreads);
  state.SetItemsProcessed(state.iterations() * num_results);
  state.SetComplexityN(state.range(0));
}
BENCHMARK(BM_PSTQueryAllElementsCilkthreaded)
    ->UseRealTime()  // Needed for multithreaded benchmarks.
    ->RangeMultiplier(benchmarks::kBMRangeMultiplier)
    ->Range(benchmarks::kBMRangeLower, benchmarks::kBMRangeUpper)
    ->Unit(benchmark::kMillisecond)
    ->Complexity(benchmark::oN);

}  // namespace core

BENCHMARK_MAIN();
