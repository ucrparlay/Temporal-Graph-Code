#ifndef STATS_DENSITY_HISTOGRAM_2D_H_
#define STATS_DENSITY_HISTOGRAM_2D_H_

#include <math.h>
#include <functional>
#include <iostream>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include <algorithm>
#include <boost/format.hpp>
#include <boost/histogram.hpp>
#include <boost/histogram/ostream.hpp>
#include <cassert>
#include <iostream>
#include <sstream>

namespace stats {

using namespace boost::histogram;

// See numpy.diff.
template <typename IntType>
std::vector<IntType> Diff(const std::vector<IntType>& in) {
  std::vector<IntType> out(in.size());
  std::transform(
      in.cbegin(), in.cend() - 1, in.cbegin() + 1, out.begin(),
      [](IntType e1, IntType e2) noexcept -> IntType { return e2 - e1; });

  return out;
}

// See numpy.digitize.
template <typename IntType, typename HistogramAxis>
std::vector<IntType> Digitize(const std::vector<IntType>& values,
                              const HistogramAxis& axis) {
  std::vector<IntType> indexes(values.size());
  std::transform(
      values.cbegin(), values.cend(), indexes.begin(),
      [axis](IntType e1) noexcept -> IntType { return axis.index(e1); });

  return indexes;
}

template <typename IntType>
class DensityHistogram2D {
  static_assert(std::is_integral<IntType>::value,
                "DensityHistogram2D axis ranges must be an integral type.");

 private:
  // Number of bins in the density histogram.
  size_t n_bins_;

  // Cached total sum of histogram bins: optimization used for computing
  // density.
  std::optional<unsigned long> sum_;

  // Axis limits.
  IntType x_start_;
  IntType x_end_;
  IntType y_start_;
  IntType y_end_;

  // X axis.
  axis::regular<> x_axis_;

  // Y axis.
  axis::regular<> y_axis_;

  // Histogram: thread-safe for insertion.
  //
  // NOTE: size_t here is the *counter* type, not the type stored in the
  // histogram.
  histogram<std::tuple<axis::regular<>, axis::regular<>>,
            storage_adaptor<
                std::vector<accumulators::count<size_t, true>,
                            std::allocator<accumulators::count<size_t, true>>>>>
      hist2d_;

 public:
  // Limits: [x_start, x_end), [y_start, y_end).
  DensityHistogram2D(size_t n_bins, IntType x_start, IntType x_end,
                     IntType y_start, IntType y_end)
      : n_bins_(n_bins),  // per dimension
        sum_(std::nullopt),
        x_start_(x_start),
        x_end_(x_end),
        y_start_(y_start),
        y_end_(y_end),
        x_axis_(n_bins, x_start, x_end),
        y_axis_(n_bins, y_start, y_end) {
    hist2d_ = make_histogram_with(
        dense_storage<accumulators::count<size_t, true>>(), x_axis_, y_axis_);
  }

  // Thread-safe.
  void AddItem(IntType x_value, IntType y_value) { hist2d_(x_value, y_value); }

  // Does not return a value if input ranges are outside of histogram ranges.
  std::optional<double> GetDensity(IntType x_start, IntType x_end,
                                   IntType y_start, IntType y_end) {
    // TODO: assert error instead.
    if (x_start >= x_end || y_start >= y_end) {
      return std::nullopt;
    }

    // XXX assumes that no under/overflow bins were used.
    bool is_x_outside = x_end < x_start_ || x_start > x_end_;
    bool is_y_outside = y_end < y_start_ || y_start > y_end_;
    if (is_x_outside || is_y_outside) {
      return std::nullopt;
    }

    // Values are within range, but we just don't have any.
    if (!sum_.has_value() || *sum_ == 0) {
      std::cerr << "no values on histogram!" << std::endl;
      return std::nullopt;
    }

    auto bins_sum = SumBins(x_start, x_end, y_start, y_end);

    if (bins_sum == 0) {
      return std::nullopt;
    }

    double d = double(bins_sum) / double(*sum_);

    return d;
  }

  // Same as GetDensity, but also returns the underlying bin counts as a tuple
  // with the following format:
  //
  // <density, query_bin_count, total_bin_count>.
  //
  // XXX: This function is a bit too Python-y for my taste.  But there's no way
  // around it if we want to use adaptive density thresholds in TemporalGraph
  // without having explicit knowledge here of the caller.
  std::optional<std::tuple<double, unsigned long, unsigned long>>
  GetDensityAndCounts(IntType x_start, IntType x_end, IntType y_start,
                      IntType y_end) {
    // TODO: assert error instead.
    if (x_start >= x_end || y_start >= y_end) {
      return std::nullopt;
    }

    // XXX assumes that no under/overflow bins were used.
    bool is_x_outside = x_end < x_start_ || x_start > x_end_;
    bool is_y_outside = y_end < y_start_ || y_start > y_end_;
    if (is_x_outside || is_y_outside) {
      return std::nullopt;
    }

    // Values are within range, but we just don't have any.
    if (!sum_.has_value() || *sum_ == 0) {
      std::cerr << "no values on histogram!" << std::endl;
      return std::nullopt;
    }

    auto bins_sum = SumBins(x_start, x_end, y_start, y_end);

    if (bins_sum == 0) {
      /*
      std::cerr << "bins_sum is 0!";
      std::cerr << ", x_start=" << x_start << ", x_start_=" << x_start_
                << ", x_end=" << x_end << ", x_end_=" << x_end_
                << ", y_start=" << y_start << ", y_start_=" << y_start_
                << ", y_end=" << y_end << ", y_end_=" << y_end_ << std::endl;
      auto s = SumBins(x_start, x_end, y_start_, y_end_);
      std::cerr << "sum using y limits=" << s << std::endl;

      s = SumBins(x_start_, x_end_, y_start, y_end);
      std::cerr << "sum using x limits=" << s << std::endl;

      s = SumBins(x_start_, x_end, y_start, y_end);
      std::cerr << "sum using x lower limit=" << s << std::endl;

      s = SumBins(x_start, x_end_, y_start, y_end);
      std::cerr << "sum using x upper limit=" << s << std::endl;

      s = SumBins(x_start_, x_end / 10, y_start, y_end);
      std::cerr << "sum using x lower limit and user upper x limit div 10=" << s
                << std::endl;
      */

      return std::nullopt;
    }

    double d = double(bins_sum) / double(*sum_);

    return std::make_tuple(d, bins_sum, *sum_);
  }

  void PrintFrequencies() {
    std::ostringstream os2;
    os2 << "\nDensityHistogram2D bin freqs:\n";
    for (auto&& x : indexed(hist2d_)) {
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
  }

  void PrintNonZeroFrequencies() {
    std::ostringstream os2;
    os2 << "\nDensityHistogram2D non-zero bin freqs:\n";
    unsigned long sum = 0;
    for (auto&& x : indexed(hist2d_)) {
      // x is a special acessor object
      const auto v = *x;  // "dereference" to get the bin value
      if (v > 0) {
        const auto i = x.index(0);  // current index along first axis
        const auto j = x.index(1);  // current index along second axis
        const auto b0 = x.bin(0);   // current bin interval along first axis
        const auto b1 = x.bin(1);   // current bin interval along second axis
        os2 << boost::format("%i %i [%2i, %i) [%2i, %i): %i\n") % i % j %
                   b0.lower() % b0.upper() % b1.lower() % b1.upper() % v;
        sum += v.value();
      }
    }
    std::cout << os2.str() << std::flush;
    std::cerr << "freqs sum = " << sum << std::endl;
    std::cerr << "hist sum = " << *sum_ << std::endl;
  }

  size_t SizeInBytes() {
    size_t n_bytes = sizeof(n_bins_) + sizeof(sum_) + sizeof(x_start_) +
                     sizeof(x_end_) + sizeof(y_start_) + sizeof(y_end_) +
                     sizeof(x_axis_) + sizeof(y_axis_) + sizeof(hist2d_);

    return n_bytes;
  }

  // NOTE: Should only be called by a single thread, and only once.
  void DoneFilling() {
    if (!sum_.has_value()) {
      // could still be 0.
      sum_ = static_cast<unsigned long>(algorithm::sum(hist2d_));
      return;
    }

    std::cerr << "ERROR: DensityHistogram2D::DoneFilling called more than once!"
              << std::endl;
  }

  std::optional<unsigned long> Sum() const { return sum_; }

  // XXX: Assumes no under/overflow bins are ever used.
  IntType MinX() const { return x_start_; }
  IntType MaxX() const { return x_end_; }
  IntType MinY() const { return y_start_; }
  IntType MaxY() const { return y_end_; }

 private:
  // x: [x_start, x_end), y: [y_start, y_end)
  unsigned long SumBins(double x_start, double x_end, double y_start,
                        double y_end) {
    unsigned long sum = 0;

    // These can still point to underflow/overflow bin if the values are
    // outside of hist2d range. This is ok: the sum will be correct so long
    // as no values are already present in underflow/overflow bin.
    int i_start = x_axis_.index(x_start);
    int i_end = x_axis_.index(x_end);
    int j_start = y_axis_.index(y_start);
    int j_end = y_axis_.index(y_end);
    /*
        std::cerr << "x_start = " << x_start << " -> xidx=" << i_start << ",
       x_end "
                  << x_end << " -> xidx=" << i_end << ", y_start = " << y_start
                  << " -> yidx=" << j_start << ", y_end = " << y_end
                  << " -> yidx = " << j_end << std::endl;
    */
    for (int i = i_start; i < i_end; i++) {
      for (int j = j_start; j < j_end; j++) {
        sum += hist2d_.at(i, j).value();
      }
    }

    return sum;
  }
};

}  // namespace stats

#endif  // STATS_DENSITY_HISTOGRAM_2D_H_
