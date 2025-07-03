
#include <iostream>

#include "gflags/gflags.h"

using namespace std;

DEFINE_uint32(n, 5, "graph size");
DEFINE_uint32(m, 10, "number of edges");

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "n = " << FLAGS_n << ", m = " << FLAGS_m << std::endl;

  return 0;
}
