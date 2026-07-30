#include <algorithm>

#include "core/LigraTypes.h"
#include "generators/TemporalEdgeStream.h"
#include "stats/DensityHistogram2D.h"

#include "cilk/cilk.h"
#include "gtest/gtest.h"

// TODO: add tests for GetDensityWithCounts.

namespace stats {

using namespace core;

TEST(DensityHistogram2DTest, ItWorks) {
  // 10 bins on each axis, x:[0, 10), y: [0, 10)
  size_t n_bins = 10;
  Timestamp x_s = Timestamp(0);
  Timestamp x_e = Timestamp(10);
  Timestamp y_s = Timestamp(0);
  Timestamp y_e = Timestamp(10);

  DensityHistogram2D<Timestamp> h(n_bins, x_s, x_e, y_s, y_e);
  EXPECT_EQ(h.MinX(), 0);
  EXPECT_EQ(h.MaxX(), 10);
  EXPECT_EQ(h.MinY(), 0);
  EXPECT_EQ(h.MaxY(), 10);

  // This is a 10 x 10 square histgram, with all values in the diagonal.
  cilk_for(size_t i = 0; i < 100000; i++) {
    Timestamp x = Timestamp(i % n_bins);
    Timestamp y = Timestamp(i % n_bins);
    h.AddItem(x, y);
  }

  // Calling without DoneFilling should give no value for density.
  auto d = h.GetDensity(x_s, x_e, y_s, y_e);
  EXPECT_EQ(d.has_value(), false);

  // After signaling we're done filling, density reported is correct.
  h.DoneFilling();
  d = h.GetDensity(x_s, x_e, y_s, y_e);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 1.0);

  // Frequencies should also be correct
  h.PrintNonZeroFrequencies();

  // Out of range on X axis.
  d = h.GetDensity(x_s - 100, x_e - 100, y_s, y_e);
  EXPECT_EQ(d.has_value(), false);

  // Out of range on Y axis.
  d = h.GetDensity(x_s, x_e, y_s + 100, y_e + 100);
  EXPECT_EQ(d.has_value(), false);

  // First half of X axis, entire Y axis range.
  d = h.GetDensity(x_s, x_e / 2, y_s, y_e);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 0.5);

  // Entire X axis range, second half of Y axis.
  d = h.GetDensity(x_s, x_e, y_e / 2, y_e);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 0.5);

  // Upper quadrant should also have half, since we made the histogram have all
  // its values in the diagonal.
  d = h.GetDensity(x_s, x_e / 2, y_s, y_e / 2);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 0.5);

  d = h.GetDensity(0, 3, 0, 3);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 0.3);

  // No values in the lower left quadrant.
  d = h.GetDensity(0, 5, 5, 10);
  EXPECT_EQ(d.has_value(), false);

  // lower selectivities
  d = h.GetDensity(0, 1, 0, 1);
  EXPECT_EQ(d.has_value(), true);
  EXPECT_EQ(*d, 0.1);
}

TEST(DensityHistogram2D, ItWorksSyntheticGraph) {
  int n_edges = 10000000;  // 1M edges.
  int max_id = 1000;       // 1K nodes

  generators::TemporalEdgeStream edge_stream(n_edges, 1, max_id);

  // get the max start time here; we don't need to do this for duration because
  // that one we know
  std::cerr << "generating edges..." << std::endl;
  int min_start_time = std::numeric_limits<int>::max();
  int max_start_time = std::numeric_limits<int>::min();
  int min_duration = std::numeric_limits<int>::max();
  int max_duration = std::numeric_limits<int>::min();

  using Interval = std::pair<Timestamp, Timestamp>;
  std::vector<Interval> intervals;

  for (int i = 0; i < n_edges; i++) {
    auto e = *edge_stream;
    int duration = (int)e.EndTime() - (int)e.StartTime();
    max_start_time = std::max(max_start_time, (int)e.StartTime());
    max_duration = std::max(max_duration, duration);
    min_start_time = std::min(min_start_time, (int)e.StartTime());
    min_duration = std::min(min_duration, duration);
    intervals.push_back(
        std::make_pair(e.StartTime(), e.EndTime() - e.StartTime()));

    ++edge_stream;
  }

  std::cerr << "min_start_time=" << min_start_time
            << ", max_start_time=" << max_start_time
            << ", min_duration=" << min_duration
            << ", max_duration=" << max_duration << std::endl;

  // 100 bins on each axis,
  // x: [min_start_time, max_start_time + 1),
  // y: [min_duration, max_duration + 1)
  size_t n_bins = 100;
  Timestamp x_s = Timestamp(min_start_time);
  Timestamp x_e = Timestamp(max_start_time + 1);
  Timestamp y_s = Timestamp(min_duration);
  Timestamp y_e = Timestamp(max_duration + 1);

  DensityHistogram2D<Timestamp> h(n_bins, x_s, x_e, y_s, y_e);
  EXPECT_EQ(h.MinX(), min_start_time);
  EXPECT_EQ(h.MaxX(), max_start_time + 1);
  EXPECT_EQ(h.MinY(), min_duration);
  EXPECT_EQ(h.MaxY(), max_duration + 1);

  cilk_for(size_t i = 0; i < intervals.size(); i++) {
    h.AddItem(intervals[i].first, intervals[i].second);
  }
  h.DoneFilling();

  auto s = h.Sum();
  EXPECT_EQ(s.has_value(), true);
  EXPECT_EQ(*s, n_edges);  // so no overflow / underflow

  // h.PrintNonZeroFrequencies();
}

}  // namespace stats

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
