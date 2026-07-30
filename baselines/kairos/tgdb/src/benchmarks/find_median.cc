#include <algorithm>
#include <iostream>
#include <parallel/algorithm>
#include <tuple>

// to print tuples
#include "core/util.h"

#include "pbbs/common/gettime.h"
#include "pbbs/common/sequence.h"

timer nth_element_t, gnu_parallel_t;

// for util.h functions
using namespace core;

// NOTE: there is a *very* similar benchmark in this directory. Will remove that
// one at some point :)

namespace {
using Tuple2 = std::tuple<long int, long int>;

static bool cmp1(const Tuple2& lhs, const Tuple2& rhs) {
  return std::get<1>(lhs) < std::get<1>(rhs);
}
}  // namespace

int main() {
  // 10k to 1B:
  for (long int n = 10000; n < 1000000001; n *= 10) {
    Tuple2* v = newA(Tuple2, n);
    size_t mid_idx = n / 2;

    // use PRNG numbers in the range of [0, n) for both dimensions
    cilk_for(size_t i = 0; i < n; i++) {
      long int x = rand() % n;
      long int y = rand() % n;
      v[i] = Tuple2{x, y};
    }

    // using nth_element:
    nth_element_t.start();
    std::nth_element(v, v + mid_idx, v + n, cmp1);
    nth_element_t.stop();

    std::cerr << "mid point: " << v[mid_idx] << std::endl;

    free(v);  // always free after using, otherwise caching
    v = newA(Tuple2, n);

    // use PRNG numbers in the range of [0, n) for both dimensions
    cilk_for(size_t i = 0; i < n; i++) {
      long int x = rand() % n;
      long int y = rand() % n;
      v[i] = Tuple2{x, y};
    }

    // using gnu_parallel's version of nth_element.
    gnu_parallel_t.start();
    __gnu_parallel::nth_element(v, v + mid_idx, v + n, cmp1);
    gnu_parallel_t.stop();

    // Report timings (resets timer).
    std::cerr << n << " elements:" << std::endl;
    nth_element_t.reportTotal("find median using nth_element");
    gnu_parallel_t.reportTotal("find median using __gnu_parallel");
    std::cerr << std::endl;
  }
  return 0;
}
