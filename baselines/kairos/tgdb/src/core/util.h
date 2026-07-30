#ifndef CORE_UTIL_H_
#define CORE_UTIL_H_

#include <iterator>
#include <random>
#include <tuple>
#include <vector>

// Is it possible to include instead "ligra/utils.h" ?
#include "pbbs/common/utils.h"

namespace core {

// Print any vector.
template <class T>
std::ostream& operator<<(std::ostream& os, const std::vector<T>& v) {
  os << "[";
  for (typename std::vector<T>::const_iterator it = v.begin(); it != v.end();
       ++it) {
    os << " " << *it;
  }
  os << "]";
  return os;
}

// Read data into any vector.
template <class T>
std::istream& operator>>(std::istream& is, std::vector<T>& v) {
  T e;
  while (is >> e) {
    v.push_back(e);
  }
  return is;
}

// Select element at random -- without bias -- from any container.
template <typename Iter, typename RandomGenerator>
Iter select_randomly(Iter start, Iter end, RandomGenerator& g) {
  std::uniform_int_distribution<> dis(0, std::distance(start, end) - 1);
  std::advance(start, dis(g));
  return start;
}
template <typename Iter>
Iter select_randomly(Iter start, Iter end) {
  static std::random_device rd;
  static std::mt19937 gen(rd());
  return select_randomly(start, end, gen);
}

// ============================================================================
// = Tuple packing / upacking, and otherwise general utilities slicing.
// ============================================================================

// https://stackoverflow.com/questions/8569567/get-part-of-stdtuple
// Take a slice of tuple parts, returning the slice as a lvalue reference.
//
// Example: tuple_slice<0,2>(t) (take tuple slice containing parts [0..2).
template <std::size_t Ofst, class Tuple, std::size_t... I>
constexpr auto slice_impl(Tuple&& t, std::index_sequence<I...>) {
  return std::forward_as_tuple(std::get<I + Ofst>(std::forward<Tuple>(t))...);
}

template <std::size_t I1, std::size_t I2, class Cont>
constexpr auto tuple_slice(Cont&& t) {
  static_assert(I2 >= I1, "invalid slice");
  static_assert(std::tuple_size<std::decay_t<Cont>>::value >= I2,
                "slice index out of bounds");

  return slice_impl<I1>(std::forward<Cont>(t),
                        std::make_index_sequence<I2 - I1>{});
}

// Print any tuple.
template <typename... Ts>
std::ostream& operator<<(std::ostream& os, std::tuple<Ts...> const& theTuple) {
  std::apply(
      // This is a lambda function that takes a tuple and expands it to be
      // able to print each individual argument.
      [&os](Ts const&... tupleArgs) {
        os << '[';
        std::size_t n{0};
        // If we reached the end (that is, if n has met the number of tuple
        // arguments (sizeof...(Ts) will be the same as n), then we're done and
        // no longer print commas in between.
        //
        // The specific operator being used here is this one:
        // https://en.cppreference.com/w/cpp/language/sizeof...
        ((os << tupleArgs << (++n != sizeof...(Ts) ? ", " : "")), ...);
        os << ']';
      },
      theTuple);
  return os;
}

// https://stackoverflow.com/questions/14852593/removing-the-first-type-of-a-stdtuple
// Remove single field of any tuple.
template <size_t I, typename T>
struct remove_ith_type {};

template <typename T, typename... Ts>
struct remove_ith_type<0, std::tuple<T, Ts...>> {
  typedef std::tuple<Ts...> type;
};

template <size_t I, typename T, typename... Ts>
struct remove_ith_type<I, std::tuple<T, Ts...>> {
  typedef decltype(std::tuple_cat(
      std::declval<std::tuple<T>>(),
      std::declval<typename remove_ith_type<I - 1, std::tuple<Ts...>>::type>()))
      type;
};

// ============================================================================
// = Utilities below are useful for parallel sampling, as STL's distributions
// = do not support concurrent access.
// ============================================================================
double expon(double lambda);
double rand_val(double lower, double upper);

// Generate exponentially distributed random value. Each value represents the
// interval between two random events that are independent but statistically
// defined by a constant average rate of occurrence (lambda parameter).
double expon(double lambda) {
  double z = 0;

  // We want 0.0 < z < 1.0.
  while ((z == 0.0) || (z == 1.0)) {
    z = rand_val(0.0, 1.0);
  }

  return -log(z) * (1 / lambda);
}

// Generate uniformly distributed random value within a range [lower,upper].
double rand_val(double lower, double upper) {
  return ((upper - lower) * ((double)rand() / RAND_MAX)) + lower;
}

// Inspired by pbbs and ligra-style sampling.

}  // namespace core

#endif  // CORE_UTIL_H_
