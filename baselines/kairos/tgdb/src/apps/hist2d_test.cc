#include <algorithm>
#include <boost/format.hpp>
#include <boost/histogram.hpp>
#include <boost/histogram/ostream.hpp>
#include <cassert>
#include <iostream>
#include <sstream>

#include "cilk/cilk.h"

template <typename T>
std::vector<T> diff(const std::vector<T>& in) {
  std::vector<T> out(in.size());
  std::transform(in.cbegin(), in.cend() - 1, in.cbegin() + 1, out.begin(),
                 [](T e1, T e2) noexcept -> T { return e2 - e1; });

  return out;
}

template <typename T, typename HistogramAxis>
std::vector<T> digitize(const std::vector<T>& values,
                        const HistogramAxis& axis) {
  std::vector<T> indexes(values.size());
  std::transform(values.cbegin(), values.cend(), indexes.begin(),
                 [axis](T e1) noexcept -> T { return axis.index(e1); });

  return indexes;
}

template <typename Histogram>
double sum_bins(const Histogram& hist, unsigned x_start, unsigned x_end,
                unsigned y_start, unsigned y_end) {
  double sum = 0.0;
  for (unsigned i = x_start; i < x_end; i++) {
    for (unsigned j = y_start; j < y_end; j++) {
      sum += hist.at(i, j);
    }
  }

  return sum;
}

int main() {
  using namespace boost::histogram;

  unsigned n_bins = 5;  // per dimension
  unsigned start = 1;   // left end of first bin
  unsigned end = 101;   // right end last bin
  auto x_axis = axis::regular<>(n_bins, start, end);
  auto y_axis = axis::regular<>(n_bins, start, end);

  std::cout << "x_axis: " << boost::core::demangle(typeid(x_axis).name())
            << std::endl;

  // 2d histogram with equal ranges on both axis: will be used for partial_sum
  auto h1 = make_histogram(x_axis, y_axis);
  std::cout << "h1: " << boost::core::demangle(typeid(h1).name()) << std::endl;

  // same as 2d histogram above, but with thread-safety guarantees for filling
  auto h2 = make_histogram_with(
      dense_storage<accumulators::thread_safe<unsigned>>(), x_axis, y_axis);
  std::cout << "h2: " << boost::core::demangle(typeid(h2).name()) << std::endl;

  // values to push onto histograms; purposefully none going to under/overflow
  // bins.
  std::vector<int> x_vals = {1, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
  std::vector<int> y_vals = {20, 30, 40};

  // util functions
  std::cout << "x_vals:\n[\t";
  for (auto&& x : x_vals) {
    std::cout << x << "\t";
  }
  std::cout << "]\n";
  auto diff_vals = diff(x_vals);
  std::cout << "diff(vals):\n[\t";
  for (auto&& val : diff_vals) {
    std::cout << val << "\t";
  }
  std::cout << "]\n";
  std::cout << "digitize(x_vals, x_axis):\n[\t";
  auto x_idx = digitize(x_vals, x_axis);
  for (auto&& val : x_idx) {
    std::cout << val << "\t";
  }
  std::cout << "]\n";
  std::cout << "digitize(diff_vals, y_axis):\n[\t";
  auto y_idx = digitize(diff_vals, y_axis);
  for (auto&& val : y_idx) {
    std::cout << val << "\t";
  }
  std::cout << "]\n";

  // push values to cumsum histogram.
  for (auto&& x : x_vals) {
    for (auto&& y : y_vals) {
      h1(x, y);
    }
  }

  /*
    std::cout << "h1.at(9,8) = " << h.at(9, 8) << std::endl;
    std::cout << "h1.rank() = " << h.rank() << std::endl;
    std::cout << "h1.size() = " << h.size() << std::endl;

    // default printer
    std::ostringstream os;
    os << h1;
    std::cout << os.str() << std::endl;
  */

  cilk_for(unsigned i = 0; i < x_vals.size(); i++) {
    cilk_for(unsigned j = 0; j < y_vals.size(); j++) {
      h2(x_vals[i], y_vals[j]);
    }
  }
  // cilk_for(unsigned i = 0; i < 4000; ++i) { h2(i % 10, i % 10); }
  // cilk_for(unsigned i = 0; i < 1000000; ++i) { h2(20, 21); }

  // compute cumulative sum, overriding cell values; cannot be done over
  // thread-safe hist.
  auto ind1 = indexed(h1);
  std::partial_sum(ind1.begin(), ind1.end(), ind1.begin());

  // iterate over bins of cumulative sum histogram
  std::cout << "\nh1 (cumulative sum):\n";
  for (auto&& x : ind1) {
    std::cout << "bin (" << x.index(0) << "," << x.index(1) << "): ["
              << x.bin().lower() << ", " << x.bin().upper() << ") = " << *x
              << std::endl;
  }

  std::cout << "\nh2 (raw counts):\n";
  auto ind2 = indexed(h2);
  for (auto&& x : ind2) {
    std::cout << "bin (" << x.index(0) << "," << x.index(1) << "): ["
              << x.bin().lower() << ", " << x.bin().upper() << ") = " << *x
              << std::endl;
  }

  std::ostringstream os2;
  os2 << "\nh2 (another way of printing):\n";
  for (auto&& x : ind2) {
    // x is a special accessor object
    const auto i = x.index(0);  // current index along first axis
    const auto j = x.index(1);  // current index along second axis
    const auto b0 = x.bin(0);   // current bin interval along first axis
    const auto b1 = x.bin(1);   // current bin interval along second axis
    const auto v = *x;          // "dereference" to get the bin value
    os2 << boost::format("%i %i [%2i, %i) [%2i, %i): %i\n") % i % j %
               b0.lower() % b0.upper() % b1.lower() % b1.upper() % v;
  }
  std::cout << os2.str() << std::flush;

  std::cout << "idxs of elements that are not on the histogram:" << std::endl;
  std::cout << "underflow bin:" << x_axis.index(x_vals[0] - 1000) << std::endl;
  std::cout << "overflow bin:" << x_axis.index(x_vals[x_vals.size() - 1] + 1000)
            << std::endl;

  // two ways of computing sum: last bin of cum sum h1, or sum over all h2 bins.
  std::cout << "sum (h1) = " << h1.at(n_bins - 1, n_bins - 1) << std::endl;
  std::cout << "sum (h2) = " << algorithm::sum(h2) << std::endl;

  // purposefully excluding under/overflow bins:
  for (unsigned i = 0; i < n_bins - 2; i++) {
    for (unsigned j = 0; j < n_bins - 2; j++) {
      unsigned i_start = i;
      unsigned i_end = i_start + 2;
      unsigned j_start = j;
      unsigned j_end = j_start + 2;
      std::cout << "\nsum_bins -> i: [" << i_start << ", " << i_end << "), j: ["
                << j_start << ", " << j_end << "): ";
      std::cout << sum_bins(h2, i_start, i_end, j_start, j_end) << std::endl;
    }
  }
}
