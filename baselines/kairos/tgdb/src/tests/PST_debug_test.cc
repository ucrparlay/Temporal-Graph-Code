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

/*
TEST(PSTDebugTest, DrawTree) {
  std::vector<UI64Interval> intervals = {
      UI64Interval(1, 111), UI64Interval(2, 110), UI64Interval(3, 19),
      UI64Interval(4, 18),  UI64Interval(5, 17),  UI64Interval(6, 16),
      UI64Interval(7, 15),  UI64Interval(8, 14),  UI64Interval(9, 13),
      UI64Interval(10, 12), UI64Interval(11, 11)};

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(tree.Size(), intervals.size());

  tree.Draw();
}

TEST(PSTDebugTest, QueryLarge) {
size_t capacity = 258;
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
*/
}  // namespace core

int main(int argc, char** argv) {
  google::InitGoogleLogging(argv[0]);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
