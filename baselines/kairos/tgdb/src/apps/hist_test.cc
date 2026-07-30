#include <iostream>
#include <vector>

#include "pbbs/common/lib/histogram.h"
#include "pbbs/common/lib/random.h"

int main() {
  pbbs::random r(0);
  // pbbs::sequence<int> in(n, [&](size_t i) { return r.ith_rand(i) % n; });

  // same as above, but just an example with a ::sequence from std::vector.
  std::vector<int> v{1, 2, 3, 4, 5, 6, 7, 8};

  pbbs::sequence<int> in(v.data(), v.size());
  pbbs::sequence<int> out(v.size());
  size_t n_bins = 4;
  out = pbbs::histogram<int>(in, n_bins);

  for (auto i = 0; i < n_bins; i++) {
    std::cout << out[i] << std::endl;
  }

  return 0;
}
