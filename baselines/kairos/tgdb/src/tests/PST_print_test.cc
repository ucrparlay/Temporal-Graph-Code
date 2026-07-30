#include "core/PST.h"

#include <algorithm>
#include <vector>

#include "gtest/gtest.h"

namespace core {

TEST(PSTDebugTest, QueryLarge) {
  size_t capacity = 10;
  std::vector<UI64Interval> intervals;
  intervals.reserve(capacity);
  for (size_t i = 0; i < capacity; i++) {
    intervals.push_back(UI64Interval(i, i + 2));
  }

  PST<UI64Interval> tree(intervals);
  EXPECT_EQ(capacity, intervals.size());
  /*
    size_t max_heap = capacity;
    size_t min_BST = 0u;
    size_t max_BST = capacity + 2;
    std::vector<UI64Interval> results = tree.Query(max_heap, min_BST, max_BST);
    EXPECT_EQ(capacity, results.size());
  */
  std::cerr << tree << std::endl;
}

}  // namespace core

int main(int argc, char** argv) {
  google::InitGoogleLogging(argv[0]);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
