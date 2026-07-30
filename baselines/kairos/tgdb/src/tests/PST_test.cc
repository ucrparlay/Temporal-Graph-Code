#include "core/PST.h"

#include <algorithm>
#include <vector>

#include "gtest/gtest.h"

namespace core {

TEST(PSTTest, DrawTree) {
  /*
    std::vector<UI64Interval> intervals = {
        UI64Interval(1, 111), UI64Interval(2, 110), UI64Interval(3, 19),
        UI64Interval(4, 18),  UI64Interval(5, 17),  UI64Interval(6, 16),
        UI64Interval(7, 15),  UI64Interval(8, 14),  UI64Interval(9, 13),
        UI64Interval(10, 12), UI64Interval(11, 11)};
  */

  std::vector<UI64Interval> intervals = {UI64Interval(5, 7), UI64Interval(4, 6),
                                         UI64Interval(3, 5), UI64Interval(2, 4),
                                         UI64Interval(1, 3)};

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(tree.Size(), intervals.size());

  tree.Draw();
}

TEST(PSTTest, ItWorksUI64Interval) {
  std::vector<UI64Interval> intervals = {UI64Interval(5, 1), UI64Interval(4, 2),
                                         UI64Interval(3, 3), UI64Interval(2, 4),
                                         UI64Interval(1, 5)};
  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(tree.Size(), intervals.size());

  std::vector<UI64Interval> results = tree.ReportInTree(3);

  std::vector<UI64Interval> expected = {UI64Interval(1, 5), UI64Interval(3, 3),
                                        UI64Interval(2, 4)};

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, ItWorksTimeInterval) {
  std::vector<TimeInterval> intervals = {TimeInterval(5, 1), TimeInterval(4, 2),
                                         TimeInterval(3, 3), TimeInterval(2, 4),
                                         TimeInterval(1, 5)};
  PST<TimeInterval> tree(intervals);
  EXPECT_EQ(tree.Size(), intervals.size());

  std::vector<TimeInterval> results = tree.ReportInTree(3);

  std::vector<TimeInterval> expected = {TimeInterval(1, 5), TimeInterval(3, 3),
                                        TimeInterval(2, 4)};

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, ItWorksTimeIntervalUI64Data) {
  std::vector<TimeIntervalUI64Data> intervals = {
      TimeIntervalUI64Data(5, 1, 999), TimeIntervalUI64Data(4, 2, 998),
      TimeIntervalUI64Data(3, 3, 997), TimeIntervalUI64Data(2, 4, 996),
      TimeIntervalUI64Data(1, 5, 996)};
  PST<TimeIntervalUI64Data> tree(intervals);
  EXPECT_EQ(tree.Size(), intervals.size());

  std::vector<TimeIntervalUI64Data> results = tree.ReportInTree(3);

  std::vector<TimeIntervalUI64Data> expected = {
      TimeIntervalUI64Data(1, 5, 996), TimeIntervalUI64Data(3, 3, 997),
      TimeIntervalUI64Data(2, 4, 996)};

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, ItWorksQueryWithPSTOddSize) {
  std::vector<UI64Interval> intervals = {UI64Interval(5, 7), UI64Interval(4, 6),
                                         UI64Interval(3, 5), UI64Interval(2, 4),
                                         UI64Interval(1, 3)};
  PST<UI64Interval> tree(intervals);
  std::vector<UI64Interval> results =
      tree.Query(9u /* max_heap */, 0u /* min_BST */, 10u /* max_BST */);

  // Sort results so that we can check each one is expected.
  //  std::sort(intervals.begin(), intervals.end(),
  //            [](const UI64Interval& lhs, const UI64Interval& rhs) -> bool {
  //              return lhs.X() < rhs.X();
  //            });
  std::sort(intervals.begin(), intervals.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), intervals.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], intervals[i]);
  }
}

TEST(PSTTest, ItWorksQueryParallelWithPSTOddSize) {
  std::vector<TimeIntervalUI64Data> intervals = {
      TimeIntervalUI64Data(5, 7, 999), TimeIntervalUI64Data(4, 6, 998),
      TimeIntervalUI64Data(3, 5, 997), TimeIntervalUI64Data(2, 4, 996),
      TimeIntervalUI64Data(1, 3, 995)};
  PST<TimeIntervalUI64Data> tree(intervals);
  size_t max_heap = 9u;
  size_t min_BST = 0u;
  size_t max_BST = 10u;
  std::vector<TimeIntervalUI64Data> results =
      tree.QueryParallel(max_heap, min_BST, max_BST);

  // Sort results so that we can check each one is expected.
  std::sort(intervals.begin(), intervals.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), intervals.size());
  size_t count = 0;
  for (const TimeIntervalUI64Data& interval : results) {
    EXPECT_EQ(interval, intervals[count++]);
  }

  EXPECT_EQ(results.size(), tree.CountResults(max_heap, min_BST, max_BST));
}

TEST(PSTTest, ItWorksQueryParallelLocalArraysWithPSTOddSize) {
  std::vector<TimeIntervalUI64Data> intervals = {
      TimeIntervalUI64Data(5, 7, 999), TimeIntervalUI64Data(4, 6, 998),
      TimeIntervalUI64Data(3, 5, 997), TimeIntervalUI64Data(2, 4, 996),
      TimeIntervalUI64Data(1, 3, 995)};
  PST<TimeIntervalUI64Data> tree(intervals);
  size_t max_heap = 9u;
  size_t min_BST = 0u;
  size_t max_BST = 10u;
  std::vector<TimeIntervalUI64Data> results =
      tree.QueryParallelLocalArrays(max_heap, min_BST, max_BST);

  // Sort results so that we can check each one is expected.
  std::sort(intervals.begin(), intervals.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), intervals.size());
  size_t count = 0;
  for (const TimeIntervalUI64Data& interval : results) {
    EXPECT_EQ(interval, intervals[count++]);
  }

  EXPECT_EQ(results.size(), tree.CountResults(max_heap, min_BST, max_BST));
}

TEST(PSTTest, ItWorksCountResults) {
  std::vector<TimeIntervalUI64Data> intervals = {
      TimeIntervalUI64Data(5, 7, 999), TimeIntervalUI64Data(4, 6, 998),
      TimeIntervalUI64Data(3, 5, 997), TimeIntervalUI64Data(2, 4, 996),
      TimeIntervalUI64Data(1, 3, 995)};
  PST<TimeIntervalUI64Data> tree(intervals);

  auto results = tree.QueryParallel(0, 0, 0);
  EXPECT_EQ(results.size(), 0);
  EXPECT_EQ(results.size(), tree.CountResults(0, 0, 0));

  results = tree.QueryParallel(10, 0, 10);
  EXPECT_EQ(results.size(), intervals.size());
  EXPECT_EQ(tree.CountResults(10, 0, 10), intervals.size());

  // TODO: check more corner cases.
}

TEST(PSTTest, ItWorksQueryWithPSTEvenSize) {
  std::vector<UI64Interval> intervals = {UI64Interval(1, 3), UI64Interval(2, 4),
                                         UI64Interval(3, 5),
                                         UI64Interval(4, 6)};
  PST<UI64Interval> tree(intervals);
  std::vector<UI64Interval> results =
      tree.Query(9u /* max_heap */, 0u /* min_BST */, 10u /* max_BST */);
  EXPECT_EQ(results.size(), intervals.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], intervals[i]);
  }
}

TEST(PSTTest, QuerySmallRangeLeft) {
  std::vector<UI64Interval> intervals = {UI64Interval(1, 3), UI64Interval(2, 4),
                                         UI64Interval(3, 5), UI64Interval(4, 6),
                                         UI64Interval(5, 7)};
  PST<UI64Interval> tree(intervals);
  std::vector<UI64Interval> results =
      tree.Query(3 /* max_heap */, 3 /* min_BST */, 5 /* max_BST */);
  std::vector<UI64Interval> expected = {UI64Interval(1, 3), UI64Interval(2, 4),
                                        UI64Interval(3, 5)};

  // FIXME: removet this.
  // Print results.
  for (const auto& interval : results) {
    std::cout << interval << std::endl;
  }

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, QuerySmallRangeRight) {
  std::vector<UI64Interval> intervals = {UI64Interval(1, 3), UI64Interval(2, 4),
                                         UI64Interval(3, 5), UI64Interval(4, 6),
                                         UI64Interval(5, 7)};
  PST<UI64Interval> tree(intervals);
  std::vector<UI64Interval> results =
      tree.Query(5u /* max_heap */, 5u /* min_BST */, 7u /* max_BST */);
  std::vector<UI64Interval> expected = {UI64Interval(3, 5), UI64Interval(4, 6),
                                        UI64Interval(5, 7)};
  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, QuerySmallRangeMiddle) {
  std::vector<UI64Interval> intervals = {UI64Interval(1, 3), UI64Interval(2, 4),
                                         UI64Interval(3, 5), UI64Interval(4, 6),
                                         UI64Interval(5, 7)};
  PST<UI64Interval> tree(intervals);
  std::vector<UI64Interval> results =
      tree.Query(3u /* max_heap */, 5u /* min_BST */, 5u /* max_BST */);
  std::vector<UI64Interval> expected = {UI64Interval(3, 5)};
  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(PSTTest, QueryLargePSTLargeQuery) {
  size_t capacity = 100000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  size_t max_heap = capacity;
  size_t min_BST = 0u;
  size_t max_BST = capacity + 2;
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(capacity, results.size());
}

TEST(PSTTest, QueryLargePSTQueryUpperHalf) {
  size_t capacity = 100000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // (-INF,size] x [size/2,size]
  size_t max_heap = capacity;
  size_t max_BST = capacity + 2;
  size_t min_BST = max_BST / 2;
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(capacity / 2, results.size() - 1);
}

TEST(PSTTest, QueryLargePSTQueryBottomHalf) {
  size_t capacity = 100000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // (-INF,size] x [0,size/2]
  size_t max_heap = capacity / 2;
  size_t max_BST = (capacity + 2) / 2;
  size_t min_BST = 0u;
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(capacity / 2, results.size());
}

TEST(PSTTest, QueryLargePSTQueryLeftHalf) {
  size_t capacity = 100000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // (-INF,size/2] x [0,size]
  size_t max_heap = capacity / 2;
  size_t max_BST = capacity + 2;
  size_t min_BST = 0u;
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(capacity / 2, results.size() - 1);
}

// Use this test for perf:
// ./build/core/pst_test --gtest_filter=*Million*
TEST(PSTTest, QueryPSTMillionElementsQueryUpperHalf) {
  size_t capacity = 1000000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  // XXX: Uncomment this to halt execution for finer grained perf data.
  //  std::cerr << "Halted execution, press enter to continue:" << std::endl;
  //  getchar();

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // (-INF,size] x [size/2,size]
  size_t max_heap = capacity;
  size_t max_BST = capacity + 2;
  size_t min_BST = max_BST / 2;
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(capacity / 2, results.size() - 1);
}

// UI64Interval = [x, y] or [priority, key].
// So a query for (-INF, x] x [y, +INF) should give all intervals that contain
// [a, b].
TEST(PSTTest, QueryUI64IntervalsContainingInputUI64Interval) {
  size_t capacity = 10000000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // input interval = [1, 2]
  UI64Interval input = UI64Interval(1, 2);

  // (-INF,x] x [y,+INF)
  size_t max_heap = input.X();
  size_t min_BST = input.Y();
  size_t max_BST = capacity + 2;  // "+INF"

  // From the set of intervals in the tree, only [0, 2] and [1, 3] contain the
  // input interval.
  std::vector<UI64Interval> expected = {UI64Interval(0, 2), UI64Interval(1, 3)};
  std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
  EXPECT_EQ(expected.size(), results.size());

  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

// UI64Interval = [x, y] or [priority, key].
// So a query for (-INF, x] x [y, +INF) should give all intervals that contain
// [a, b].
TEST(PSTTest, QueryParallelUI64IntervalsContainingInputUI64Interval) {
  size_t capacity = 10000000;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());

  // input interval = [1, 2]
  UI64Interval input = UI64Interval(1, 2);

  // (-INF,x] x [y,+INF)
  size_t max_heap = input.X();
  size_t min_BST = input.Y();
  size_t max_BST = capacity + 2;  // "+INF"

  // From the set of intervals in the tree, only [0, 2] and [1, 3] contain the
  // input interval.
  std::vector<UI64Interval> expected = {UI64Interval(0, 2), UI64Interval(1, 3)};
  std::vector<UI64Interval> results =
      tree.QueryParallel(max_heap, min_BST, max_BST);
  EXPECT_EQ(expected.size(), results.size());

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  size_t count = 0;
  for (const UI64Interval& interval : results) {
    EXPECT_EQ(interval, expected[count++]);
  }
}

TEST(PSTDeathTest, ItFailsToBuildFromEmptyData) {
  std::vector<UI64Interval> empty;
  ASSERT_DEATH({ PST<UI64Interval> tree(empty); }, "Cannot build .*");
}

}  // namespace core

int main(int argc, char** argv) {
  google::InitGoogleLogging(argv[0]);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
