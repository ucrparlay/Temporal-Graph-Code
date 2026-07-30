#include "core/TGER.h"
#include "core/TemporalEdge.h"
#include "core/util.h"

#include <algorithm>
#include <tuple>
#include <vector>

#include "gtest/gtest.h"

namespace core {

// First dimension is assigned to "Heap", and second dimension assigned to
// "BST".
using TGERType = TGER<1, 2, TEdgeSlice>;

// Flipped: first dimension assigned to "BST", second dimension to "Heap".
using FlippedTGERType = TGER<2, 1, TEdgeSlice>;

// Draw a small tree for debugging purposes.
TEST(TGERTest, DrawSmallTree) {
  // clang-format off
  /**
   * The tree has the following edges (src, dst, start, end, weight):
   * 0 1 2 4  10
   * 0 1 3 6  10
   * 0 1 4 5  10
   * 0 1 5 7  10
   * 0 1 6 9  10
   * 0 1 8 10 10
   * 0 1 9 13 10
   */
  std::vector<TEdgeSlice> t_edges = {
      TEdgeSlice{1, 2, 4, 10},
      TEdgeSlice{1, 3, 6, 10},
      TEdgeSlice{1, 4, 5, 10},
      TEdgeSlice{1, 5, 7, 10},
      TEdgeSlice{1, 6, 9, 10},
      TEdgeSlice{1, 8, 10, 10},
      TEdgeSlice{1, 9, 13, 10}};
  // clang-format on

  TGERType tree(t_edges.data(), t_edges.size(), HeapType::kMinHeap,
                std::nullopt, 1);

  std::cerr << "tree:\n";
  tree.Draw();
  std::cerr << "tree (BST dimension):\n";
  tree.DrawBSTDimension();

  std::cerr << "\ntree (heap dimension, MIN heap):\n";
  tree.DrawHeapDimension();

  TGERType tree_max(t_edges.data(), t_edges.size(), HeapType::kMaxHeap,
                    std::nullopt, 1);
  std::cerr << "\ntree (heap dimension, MAX heap):\n";
  tree_max.DrawHeapDimension();
}

TEST(TGERTest, ItWorks) {
  std::vector<TEdge> t_edges = {
      // clang-format off
      // {src, dst, start_time, end_time, weight}
      TEdge{0, 1,  1, 20, 10},
      TEdge{0, 2,  2, 19, 20},
      TEdge{2, 3,  3, 18, 10},
      TEdge{1, 3,  4, 17, 40},
      TEdge{0, 4,  5, 16, 50},
      TEdge{4, 5,  6, 15, 60},
      TEdge{5, 3,  7, 14, 70},
      TEdge{1, 3,  8, 13, 40},
      TEdge{0, 4,  9, 12, 50},
      TEdge{4, 5, 10, 12, 60},
      TEdge{5, 3, 11, 12, 70}};
  // clang-format on

  size_t n = t_edges.size();
  /* // Using Julian's style array
   TEdgeSlice* sliced = newA(TEdgeSlice, n);
    cilk_for(size_t i = 0; i < n; i++) {
      sliced[i] = tuple_slice<1, 5>(t_edges[i]);
    }
  */
  // drop first element of tuple
  std::vector<TEdgeSlice> sliced(n);
  for (size_t i = 0; i < n; i++) {
    sliced[i] = tuple_slice<1, 5>(t_edges[i]);
  }

  TGERType tree(sliced.data(), sliced.size());
  EXPECT_EQ(tree.Size(), n);

  auto results = tree.QueryParallelLocalArrays(
      5 /* max_heap */, 14 /* min_bst */, 21 /* max_bst*/);

  /*
    // Draw the tree for debugging purposes:
    tree.Draw();
    std::cerr << "BST:\n";
    tree.DrawBSTDimension();
    std::cerr << "Heap:\n";
    tree.DrawHeapDimension();
  */

  // clang-format off
  std::vector<TEdgeSlice> expected = {
      // same as t_edges, but without the source
      // {dst, start_time, end_time, weight}
      TEdgeSlice{1, 1, 20, 10},
      TEdgeSlice{2, 2, 19, 20},
      TEdgeSlice{3, 3, 18, 10},
      TEdgeSlice{3, 4, 17, 40},
      TEdgeSlice{4, 5, 16, 50}};
  // clang-format on

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(TGERTest, ItWorksFlippedMaxHeap) {
  std::vector<TEdge> t_edges = {
      // clang-format off
      // {src, dst, start_time, end_time, weight}
      TEdge{0, 1,  1, 20, 10},
      TEdge{0, 2,  2, 19, 20},
      TEdge{2, 3,  3, 18, 10},
      TEdge{1, 3,  4, 17, 40},
      TEdge{0, 4,  5, 16, 50},
      TEdge{4, 5,  6, 15, 60},
      TEdge{5, 3,  7, 14, 70},
      TEdge{1, 3,  8, 13, 40},
      TEdge{0, 4,  9, 12, 50},
      TEdge{4, 5, 10, 12, 60},
      TEdge{5, 3, 11, 12, 70}};
  // clang-format on

  size_t n = t_edges.size();
  /* // Using Julian's style array
   TEdgeSlice* sliced = newA(TEdgeSlice, n);
    cilk_for(size_t i = 0; i < n; i++) {
      sliced[i] = tuple_slice<1, 5>(t_edges[i]);
    }
  */
  // drop first element of tuple
  std::vector<TEdgeSlice> sliced(n);
  for (size_t i = 0; i < n; i++) {
    sliced[i] = tuple_slice<1, 5>(t_edges[i]);
  }

  FlippedTGERType tree(sliced.data(), sliced.size(), HeapType::kMaxHeap,
                       std::nullopt, 1);
  EXPECT_EQ(tree.Size(), n);

  auto results = tree.QueryParallelLocalArrays(15 /* min_heap */,
                                               1 /* min_bst */, 7 /* max_bst*/);

  // Draw the tree for debugging purposes:
  tree.Draw();
  std::cerr << "BST:\n";
  tree.DrawBSTDimension();
  std::cerr << "Heap:\n";
  tree.DrawHeapDimension();

  // clang-format off
  std::vector<TEdgeSlice> expected = {
      // same as t_edges, but without the source
      // {dst, start_time, end_time, weight}
      TEdgeSlice{1,  1, 20, 10},
      TEdgeSlice{2,  2, 19, 20},
      TEdgeSlice{3,  3, 18, 10},
      TEdgeSlice{3,  4, 17, 40},
      TEdgeSlice{4,  5, 16, 50},
      TEdgeSlice{5,  6, 15, 60}};
  // clang-format on

  /*
  std::cerr << "expected:" << std::endl;
  for (size_t i = 0; i < expected.size(); i++) {
    std::cerr << expected[i] << std::endl;
  }
  std::cerr << "results:" << std::endl;
  for (size_t i = 0; i < results.size(); i++) {
    std::cerr << results[i] << std::endl;
  }
  */

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(TGERTest, ItWorksMaxHeap) {
  std::vector<TEdge> t_edges = {
      // clang-format off
      // {src, dst, start_time, end_time, weight}
      TEdge{0, 1,  1, 20, 10},
      TEdge{0, 2,  2, 19, 20},
      TEdge{2, 3,  3, 18, 10},
      TEdge{1, 3,  4, 17, 40},
      TEdge{0, 4,  5, 16, 50},
      TEdge{4, 5,  6, 15, 60},
      TEdge{5, 3,  7, 14, 70},
      TEdge{1, 3,  8, 13, 40},
      TEdge{0, 4,  9, 12, 50},
      TEdge{4, 5, 10, 12, 60},
      TEdge{5, 3, 11, 12, 70}};
  // clang-format on

  size_t n = t_edges.size();
  /* // Using Julian's style array
   TEdgeSlice* sliced = newA(TEdgeSlice, n);
    cilk_for(size_t i = 0; i < n; i++) {
      sliced[i] = tuple_slice<1, 5>(t_edges[i]);
    }
  */
  // drop first element of tuple
  std::vector<TEdgeSlice> sliced(n);
  for (size_t i = 0; i < n; i++) {
    sliced[i] = tuple_slice<1, 5>(t_edges[i]);
  }

  TGERType tree(sliced.data(), sliced.size(), HeapType::kMaxHeap);
  EXPECT_EQ(tree.Size(), n);

  auto results = tree.QueryParallelLocalArrays(
      6 /* min_heap */, 12 /* min_bst */, 21 /* max_bst*/);

  /*
    // Draw the tree for debugging purposes:
    tree.Draw();
    std::cerr << "BST:\n";
    tree.DrawBSTDimension();
    std::cerr << "Heap:\n";
    tree.DrawHeapDimension();
  */

  // clang-format off
  std::vector<TEdgeSlice> expected = {
      // same as t_edges, but without the source
      // {dst, start_time, end_time, weight}
      TEdgeSlice{5,  6, 15, 60},
      TEdgeSlice{3,  7, 14, 70},
      TEdgeSlice{3,  8, 13, 40},
      TEdgeSlice{4,  9, 12, 50},
      TEdgeSlice{5, 10, 12, 60},
      TEdgeSlice{3, 11, 12, 70}};
  // clang-format on

  /*
  std::cerr << "expected:" << std::endl;
  for (size_t i = 0; i < expected.size(); i++) {
    std::cerr << expected[i] << std::endl;
  }
  std::cerr << "results:" << std::endl;
  for (size_t i = 0; i < results.size(); i++) {
    std::cerr << results[i] << std::endl;
  }
  */

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(TGERTest, ItWorksToo) {
  std::vector<TEdgeSlice> t_edges = {
      TEdgeSlice{1, 5, 1, 10}, TEdgeSlice{2, 4, 2, 20}, TEdgeSlice{3, 3, 3, 30},
      TEdgeSlice{4, 2, 4, 40}, TEdgeSlice{5, 1, 5, 50}};

  TGERType tree(t_edges.data(), t_edges.size());
  EXPECT_EQ(tree.Size(), t_edges.size());

  std::vector<TEdgeSlice> results = tree.ReportInTree(3);

  std::vector<TEdgeSlice> expected = {TEdgeSlice{5, 1, 5, 50},
                                      TEdgeSlice{3, 3, 3, 30},
                                      TEdgeSlice{4, 2, 4, 40}};

  // Sort results so that we can check each one is expected.
  std::sort(expected.begin(), expected.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), expected.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], expected[i]);
  }
}

TEST(TGERTest, ItWorksQueryWithTGEROddSize) {
  std::vector<TEdgeSlice> t_edges = {
      TEdgeSlice{1, 5, 7, 10}, TEdgeSlice{2, 4, 6, 20}, TEdgeSlice{3, 3, 5, 30},
      TEdgeSlice{4, 2, 4, 40}, TEdgeSlice{5, 1, 3, 50}};
  TGERType tree(t_edges.data(), t_edges.size());
  std::vector<TEdgeSlice> results =
      tree.Query(9u /* max_heap */, 0u /* min_BST */, 10u /* max_BST */);

  std::sort(t_edges.begin(), t_edges.end());
  std::sort(results.begin(), results.end());

  EXPECT_EQ(results.size(), t_edges.size());
  for (size_t i = 0; i < results.size(); i++) {
    EXPECT_EQ(results[i], t_edges[i]);
  }
}

// Test that the height of the tree is correct.
TEST(TGERTest, HeightIsCorrect) {
  // Create tree with height 1.
  std::vector<TEdgeSlice> t_edges1 = {TEdgeSlice{1, 5, 7, 10}};
  TGERType tree_h1(t_edges1.data(), t_edges1.size());
  EXPECT_EQ(tree_h1.Height(), 1);

  std::vector<TEdgeSlice> t_edges = {
      TEdgeSlice{1, 5, 7, 10}, TEdgeSlice{2, 4, 6, 20}, TEdgeSlice{3, 3, 5, 30},
      TEdgeSlice{4, 2, 4, 40}, TEdgeSlice{5, 1, 3, 50}};
  TGERType tree(t_edges.data(), t_edges.size(), HeapType::kMinHeap,
                std::nullopt, 1);

  // std::cerr << "tree:\n";
  // tree.DrawBSTDimension();

  EXPECT_EQ(tree.Height(), 3);
}

// Test that the balance factor of the tree is correct.
TEST(TGERTest, BalanceFactorIsCorrect) {
  // Create tree with height 1.
  std::vector<TEdgeSlice> t_edges1 = {TEdgeSlice{1, 5, 7, 10}};
  TGERType tree_h1(t_edges1.data(), t_edges1.size());
  EXPECT_EQ(tree_h1.BalanceFactor(), 0);

  // Create balanced tree with height 3.
  std::vector<TEdgeSlice> t_edges = {
      TEdgeSlice{1, 5, 7, 10}, TEdgeSlice{2, 4, 6, 20}, TEdgeSlice{3, 3, 5, 30},
      TEdgeSlice{4, 2, 4, 40}, TEdgeSlice{5, 1, 3, 50}};
  TGERType tree(t_edges.data(), t_edges.size(), HeapType::kMinHeap,
                std::nullopt, 1);

  // std::cerr << "tree:\n";
  // tree.DrawBSTDimension();

  EXPECT_EQ(tree.Height(), 3);
  EXPECT_EQ(tree.BalanceFactor(), 0);

  // Create balanced tree with height 3.
  std::vector<TEdgeSlice> t_edges2 = {
      TEdgeSlice{1, 5, 7, 10}, TEdgeSlice{2, 4, 6, 20},
      TEdgeSlice{3, 3, 5, 30}, TEdgeSlice{4, 2, 4, 40},
      TEdgeSlice{5, 1, 3, 50}, TEdgeSlice{6, 0, 2, 60}};
  TGERType tree2(t_edges2.data(), t_edges2.size(), HeapType::kMinHeap,
                 std::nullopt, 1);
  // std::cerr << "tree2:\n";
  // tree2.DrawBSTDimension();
  EXPECT_EQ(tree2.Height(), 3);
  EXPECT_EQ(tree2.BalanceFactor(), 0);

  // Create unbalanced tree with height 10. The tree is unbalanced because the
  // left subtree is much larger than the right subtree.
  size_t n = 100;
  std::vector<TEdgeSlice> t_edges3(n);
  for (int i = 1; i < n; i++) {
    // dst, start, end, weight
    t_edges3[i] = TEdgeSlice{i, i, (n - i), 10};
  }
  TGERType tree3(t_edges3.data(), t_edges3.size(), HeapType::kMinHeap,
                 std::nullopt, 1);

  /*
  std::cerr << "tree3 (BST dimension):\n";
  tree3.DrawBSTDimension();
  std::cerr << "tree3 (Heap dimension):\n";
  tree3.DrawHeapDimension();
  */

  EXPECT_EQ(tree3.Height(), 7);
  EXPECT_EQ(tree3.BalanceFactor(), 0);
}

}  // namespace core

int main(int argc, char** argv) {
  google::InitGoogleLogging(argv[0]);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
