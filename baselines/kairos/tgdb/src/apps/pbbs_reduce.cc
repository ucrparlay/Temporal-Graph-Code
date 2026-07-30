#include <iostream>
#include <vector>

#include "pbbs/common/lib/sequence_ops.h"

int main() {
  std::vector<int> v{1, 2, 3, 4, 5, 6, 7, 8};
  pbbs::sequence<int> in(v.data(), v.size());

  auto maxF = [](int x, int y) { return std::max(x, y); };
  auto minF = [](int x, int y) { return std::min(x, y); };

  int max_val = pbbs::reduce(in, maxF);
  int min_val = pbbs::reduce(in, minF);

  std::cout << "min = " << min_val << ", max = " << max_val << std::endl;

  return 0;
}
