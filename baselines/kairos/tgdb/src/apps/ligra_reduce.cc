#include <iostream>
#include <vector>

#include "ligra/utils.h"

int main() {
  std::vector<int> in{1, 2, 3, 4, 5, 6, 7, 8};

  struct maxFirstF {
    int operator()(int a, int b) const { return (a > b) ? a : b; }
  };

  /*
    size_t max_val =
        ligra::sequence::reduce<int>(in.data(), in.size(), maxFirstF());

    std::cout << "max = " << max_val << std::endl;
  */
  return 0;
}
