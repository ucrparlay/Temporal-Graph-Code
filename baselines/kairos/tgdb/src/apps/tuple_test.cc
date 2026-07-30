#include <iostream>
#include <vector>

#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "core/util.h"

#include "pbbs/common/sequence.h"

// so we can use util.h functions
using namespace core;

// ------------------------
// Expanding a tuple as a parameter pack:
// https://en.cppreference.com/w/cpp/utility/apply
int add(int first, int second) { return first + second; }

template <typename T>
T add_generic(T first, T second) {
  return first + second;
}

auto add_lambda = [](auto first, auto second) { return first + second; };

// Playing around with the idea of converting a tuple and converting it to two
// tuples: <start_time, end_time>, and a tuple payload. The order of tuple
// payload should necessarily be: neighbor, weight.
//
// HINT: maybe I don't need to be like super generic. Can just assume it will
// always be 5 arguments on that tuple, and then treat the second and third as
// start_time / end_time.
template <typename... Ts>
struct DummyPST {
  const std::string& f1_;
  const std::string& f2_;

  // TODO(jmftrindade): figure out if i can use lvalue instead to avoid
  // unnecessary copying.
  // TODO(jmftrindade): figure out a way to statically assert that the types are
  // what they're supposed to be.
  DummyPST(const std::tuple<Ts...>& tuple)
      : f1_(std::get<0>(tuple)), f2_(std::get<1>(tuple)) {
    std::cerr << "f1_ = " << f1_ << ", f2_ = " << f2_ << std::endl;
  }
};

int main() {
  // From example 2:
  std::cerr << "----- Example:\n";
  // OK: the arguments can be deduced because the function signature explicitly
  // specifies the type (int).
  std::cout << std::apply(add, std::pair(1, 2)) << '\n';

  // Error: can't deduce the function type. The reason for that is because the
  // function is templatized, so you can't
  // std::cout << std::apply(add_generic, std::make_pair(2.0f, 3.0f)) << '\n';

  // OK
  std::cout << std::apply(add_lambda, std::pair(2.0f, 3.0f)) << '\n';

  // advanced example. It's only considerd an advanced example because it
  // requires that lambda with a complicated syntax (sizeof...)
  std::tuple myTuple{25, "Hello", 9.31f, 'c'};
  std::cout << myTuple << '\n';

  std::tuple<int, int, int, int, int> t2{1, 2, 3, 4, 5};
  std::cout << "tuple slice from [2,4)=" << tuple_slice<2, 4>(t2) << std::endl;

  std::tuple<std::string, std::string> t3{"test1", "test2"};
  DummyPST d(t3);

  using Tuple5 = std::tuple<int, int, int, int, int>;
  using Tuple4 = std::tuple<int, int, int, int>;

  std::vector<Tuple5> v = {Tuple5{1, 2, 3, 4, 5}, Tuple5{6, 7, 8, 9, 10}};
  size_t n = v.size();
  for (size_t i = 0; i < n; i++) {
    std::cerr << "og = " << v[i] << std::endl;
  }

  Tuple4* sliced = newA(Tuple4, v.size());
  cilk_for(size_t i = 0; i < n; i++) { sliced[i] = tuple_slice<1, 5>(v[i]); }

  for (size_t i = 0; i < n; i++) {
    std::cerr << "sliced = " << sliced[i] << std::endl;
  }

  std::cerr << std::get<0>(t2) << std::endl;

  return 0;
}
