#include <math.h>
#include <iostream>
#include <utility>
#include <vector>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/density.hpp>
#include <boost/accumulators/statistics/max.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/min.hpp>
#include <boost/accumulators/statistics/stats.hpp>

using namespace boost::accumulators;

class DensityHistogram {
  using AccType =
      accumulator_set<int,
                      features<tag::min, tag::max, tag::mean, tag::density>>;

 public:
  DensityHistogram(size_t n_bins, size_t cache_size)
      : n_bins_(n_bins),
        n_items_(0),
        cache_size_(cache_size),
        acc_(AccType(tag::density::num_bins = n_bins,
                     tag::density::cache_size = cache_size)) {}

  void AddItem(int item) {
    acc_(item);
    n_items_++;
  }

  double GetDensity(int range_lower, int range_upper) {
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
    int avg_bin_width = n_items_ / n_bins_;
    int idx_lower = (range_lower / avg_bin_width) + 1;
    int idx_upper = (range_upper / avg_bin_width) + 1;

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

    /*
        std::cout << "range: [" << range_lower << ", " << range_upper << "]"
                  << ", values: [" << hist[idx_lower].first << ", "
                  << hist[idx_upper].first << "]";
        std::cout << ", idx: [" << idx_lower << ", " << idx_upper << "]"
                  << std::endl;
    */

    double total = 0.0;
    for (auto i = idx_lower; i < idx_upper + 1; ++i) {
      total += hist[i].second;
    }

    return total;
  }

  double Min() { return min(acc_); }

  double Max() { return max(acc_); }

  void PrintDensity() {
    auto hist = density(acc_);
    for (size_t i = 0; i < hist.size(); i++) {
      std::cout << "Bin lower bound: " << hist[i].first
                << ", Value: " << hist[i].second << std::endl;
    }

    std::cout << "n_bins = " << n_bins_ << ", cache_sz = " << cache_size_
              << ", h.size() = " << hist.size() << ", min = " << min(acc_)
              << ", max = " << max(acc_) << std::endl;
  }

 private:
  // No bins in the density histogram.
  int n_bins_;

  // Number of items in the density histogram.
  int n_items_;

  // Cache size for the density histogram.
  // TODO: hide this from the interface.
  size_t cache_size_;

  // The accumulator for all stats: min, max, mean, and density histogram.
  AccType acc_;
};

int main() {
  size_t n_items = 100000;
  size_t n_bins = n_items / 1000;
  // We want *all* items to be considered when sizing the bins:
  size_t cache_sz = n_items;

  DensityHistogram hist{n_bins, cache_sz};

  for (size_t i = 0; i < n_items; i++) {
    hist.AddItem(i);
  }

  hist.PrintDensity();

  std::cout << hist.GetDensity(100, 200) << std::endl;
  std::cout << hist.GetDensity(1000, 2000) << std::endl;
  std::cout << hist.GetDensity(999, 1999) << std::endl;
  std::cout << hist.GetDensity(1999, 2999) << std::endl;
  std::cout << hist.GetDensity(97999, 98999) << std::endl;
  std::cout << hist.GetDensity(99999, 100000) << std::endl;
  std::cout << hist.GetDensity(0, 1000000) << std::endl;

  return 0;
}
