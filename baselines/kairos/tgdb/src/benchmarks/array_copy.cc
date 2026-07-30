#include <cstring>  // memcpy
#include <iostream>
#include <tuple>
#include <vector>

// to print tuples
#include "core/util.h"

#include "pbbs/common/gettime.h"
#include "pbbs/common/sequence.h"

timer parallel_t, memcpy_t, serial_t;

// fore util.h functions
using namespace core;

int main() {
  using Tuple2 = std::tuple<int, int>;

  // 10k to 1B:
  // TODO: if of interest, use finer grained analysis here
  for (long int n = 10000; n < 1000000001; n *= 10) {
    Tuple2* src = newA(Tuple2, n);
    cilk_for(size_t i = 0; i < n; i++) { src[i] = Tuple2{i, i + 2}; }

    Tuple2* dst = newA(Tuple2, n);

    // using memcpy:
    memcpy_t.start();
    memcpy(dst, src + (size_t)0, sizeof(Tuple2) * n);
    memcpy_t.stop();

    free(dst);  // always free after using, otherwise caching
    dst = newA(Tuple2, n);

    // using parallel assignment:
    parallel_t.start();
    cilk_for(size_t i = 0; i < n; i++) { dst[i] = src[i]; }
    parallel_t.stop();

    free(dst);  // always free after using, otherwise caching
    dst = newA(Tuple2, n);

    // using serial copy via std::copy_n
    serial_t.start();
    std::copy_n(&src[0], n, dst);
    serial_t.stop();

    free(dst);  // always free after using, otherwise caching

    // Report timings (resets timer).
    std::cerr << n << " elements:" << std::endl;
    memcpy_t.reportTotal("array cp using memcpy");
    parallel_t.reportTotal("array cp using cilk_for");
    serial_t.reportTotal("array cp using std::copy_n");
    std::cerr << std::endl;
  }
  return 0;
}
