#ifndef BENCHMARKS_BENCH_CONSTANTS_H_
#define BENCHMARKS_BENCH_CONSTANTS_H_

namespace benchmarks {

const int kBMRangeMultiplier = 10;
const int kBMRangeLower = 10000;

// NOTE: Set it to a smaller upper range as needed, e.g., perhaps when debugging
// a memory leak :-)
const int kBMRangeUpper = 100000000;

}  // namespace benchmarks

#endif  // BENCHMARKS_BENCH_CONSTANTS_H_
