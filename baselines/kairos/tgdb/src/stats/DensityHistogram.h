#ifndef STATS_DENSITY_HISTOGRAM_H_
#define STATS_DENSITY_HISTOGRAM_H_

#include <math.h>
#include <functional>
#include <iostream>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/density.hpp>
#include <boost/accumulators/statistics/max.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/min.hpp>
#include <boost/accumulators/statistics/stats.hpp>

namespace stats {

using namespace boost::accumulators;

template <typename IntType>
class DensityHistogram {
  static_assert(std::is_integral<IntType>::value,
                "DensityHistogram dimension must be an integral type.");

  using AccType =
      accumulator_set<IntType,
                      features<tag::min, tag::max, tag::mean, tag::density>>;

 private:
  // Number of bins in the density histogram.
  size_t n_bins_;

  // Number of items in the density histogram.
  size_t n_items_;

  // The accumulator for all stats: min, max, mean, and density histogram.
  AccType acc_;

 public:
  // TODO: hide cache_size from interface.
  DensityHistogram(size_t n_bins, size_t cache_size)
      : n_bins_(n_bins),
        n_items_(0),
        acc_(AccType(tag::density::num_bins = n_bins,
                     tag::density::cache_size = cache_size)) {}

  void AddItem(IntType item) {
    acc_(item);
    n_items_++;
  }

  double GetDensity(IntType range_lower, IntType range_upper) {
    /*
        std::cerr << std::endl
                  << "GetDensity(" << range_lower << ", " << range_upper
                  << std::endl
                  << ")";
    */

    // TODO: assert error instead.
    if (range_upper < range_lower) {
      return 0.0;
    }

    // Optimization.
    if (range_lower <= Min() and range_upper >= Max()) {
      return 1.0;
    }

    auto hist = density(acc_);

    // NOTE: this is only true when cache_size == n_items.
    // It is also not super precise, but it's a pretty close first guess.
    // FIXME: this is WRONG!
    size_t avg_bin_width = n_items_ / n_bins_;
    size_t idx_lower = (range_lower / avg_bin_width) + 1;
    size_t idx_upper = (range_upper / avg_bin_width) + 1;

    // FIXME remove this
    std::cerr << "BEFORE LOOP! idx_lower = " << idx_lower
              << ", idx_upper = " << idx_upper << std::endl;

    // Bins are open-ended to the right. Adjust bin idx if we over/undershot.
    while (idx_lower >= 1 && idx_lower < (hist.size() - 1)) {
      if (hist[idx_lower].first > range_lower) {
        idx_lower--;
      } else if (isgreaterequal(double(range_lower),
                                hist[idx_lower + 1].first)) {
        idx_lower++;
      } else {
        break;
      }
    }
    // Ditto for upper.
    while (idx_upper >= 1 && idx_upper < (hist.size() - 1)) {
      if (hist[idx_upper].first > range_upper) {
        idx_upper--;
      } else if (isgreaterequal(double(range_upper),
                                hist[idx_upper + 1].first)) {
        idx_upper++;
      } else {
        break;
      }
    }

    // FIXME remove this
    std::cerr << "AFTER LOOP!" << std::endl;

    std::cout << "range: [" << range_lower << ", " << range_upper << "]"
              << ", values: [" << hist[idx_lower].first << ", "
              << hist[idx_upper].first << "]";
    std::cout << ", idx: [" << idx_lower << ", " << idx_upper << "]"
              << std::endl;

    double total = 0.0;
    for (auto i = idx_lower; i < idx_upper + 1; ++i) {
      /*
            std::cerr << "i = " << i << ", idx_lower = " << idx_lower
                      << ", idx_upper + 1 = " << idx_upper + 1 << std::endl;
      */
      total += hist[i].second;
    }

    return total;
  }

  double Min() { return boost::accumulators::min(acc_); }

  double Max() { return boost::accumulators::max(acc_); }

  void PrintDensity() {
    auto hist = density(acc_);
    for (size_t i = 0; i < hist.size(); i++) {
      std::cout << "Bin lower bound: " << hist[i].first
                << ", Value: " << hist[i].second << std::endl;
    }

    std::cout << "n_bins = " << n_bins_ << ", n_items = " << n_items_
              << ", h.size() = " << hist.size() << ", min = " << Min()
              << ", max = " << Max() << std::endl;
  }
};

}  // namespace stats

#endif  // STATS_DENSITY_HISTOGRAM_H_
