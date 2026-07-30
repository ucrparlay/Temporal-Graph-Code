#include <iostream>
#include <vector>

#include "pbbs/common/sequence.h"

int main() {
  std::vector<int> v{1, 2, 3, 4, 5, 6, 7, 8};

  int min_val = pbbs::sequence::reduce(v.data(), v.size(), utils::minF<int>());
  int max_val = pbbs::sequence::reduce(v.data(), v.size(), utils::maxF<int>());

  std::cout << "min = " << min_val << ", max = " << max_val << std::endl;

  std::vector<std::pair<int, int>> p{{1, 6}, {2, 3}, {4, 8}};
  struct minST {
    std::pair<int, int> operator()(const std::pair<int, int>& x,
                                   const std::pair<int, int>& y) {
      int a = std::get<0>(x);
      int b = std::get<0>(y);
      return (a < b) ? x : y;
    }
  };

  struct maxDur {
    std::pair<int, int> operator()(const std::pair<int, int>& x,
                                   const std::pair<int, int>& y) {
      int d1 = std::get<1>(x) - std::get<0>(x);
      int d2 = std::get<1>(y) - std::get<0>(y);

      return (d1 > d2) ? x : y;
    }
  };

  std::pair<int, int> min_p =
      pbbs::sequence::reduce(p.data(), p.size(), minST());
  std::cout << std::get<0>(min_p) << std::endl;

  std::pair<int, int> max_d =
      pbbs::sequence::reduce(p.data(), p.size(), maxDur());
  std::cout << std::get<1>(max_d) - std::get<0>(max_d) << std::endl;

  return 0;
}
