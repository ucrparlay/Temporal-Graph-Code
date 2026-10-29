#ifndef CORE_TGER_H_
#define CORE_TGER_H_

#include "core/LigraTypes.h"
#include "core/PMEMAlloc.h"
#include "core/TemporalEdge.h"
#include "core/TuningConstants.h"
#include "core/util.h"

#include <optional>
#include <algorithm>
#include <iostream>
#include <parallel/algorithm>
#include <type_traits>
#include <vector>

#include "cilk/cilk.h"
#include "cilk/cilk_api.h"
#include "glog/logging.h"
#include "pbbs/common/gettime.h"
#include "pbbs/common/ndHash.h"
#include "pbbs/common/sampleSort.h"
#include "pbbs/common/sequence.h"
//#include "tbb/mutex.h"

#ifdef PERF_DEBUG
timer deref_t, count_t, extract_t, vec_alloc_t, partable_alloc_t, query_t;
timer serial_query_t, serial_query_vec_init_t;
timer par_init_t, par_query_t, par_merge_init_t, par_merge_t, par_merge_psum_t,
    par_free_t;
#endif

namespace core {

// The default number of elements per leaf node.
const intT kTGERNumElementsPerLeaf = 256;

enum class HeapType { kMinHeap = 0, kMaxHeap = 1 };

// Comparator for the heap dimension in the case of max heap.
std::function<bool(Timestamp, Timestamp)> kMaxHeapPredicate =
    [](Timestamp a, Timestamp b) { return a >= b; };
std::function<bool(Timestamp, Timestamp)> kMaxHeapStopCond =
    [](Timestamp a, Timestamp b) { return a < b; };

// Comparator for the heap dimension in the case of min heap.
std::function<bool(Timestamp, Timestamp)> kMinHeapPredicate =
    [](Timestamp a, Timestamp b) { return a <= b; };
std::function<bool(Timestamp, Timestamp)> kMinHeapStopCond =
    [](Timestamp a, Timestamp b) { return a > b; };

// The assumption here is the following:
// field 0: the outgoing / incoming neighbor
// field 1: start time (as of Feb 2023, this is the "heap" dimension)
// field 2: end time (as of Feb 2023, this is the "BST" dimension)
// field 3: the weight of the edge
using IntervalT = WghTemporalEdgeTupleSlice;
// TODO(jmftrindade): Make this more generic so that it can accept both ways.
// using IntervalT = std::tuple<VertexId, Timestamp, Timestamp, EdgeWeight>;
// using IntervalT = std::tuple<Ts...>;

// Each TGER node contains an interval and pointers to its two children. In
// addition, leaf nodes store up to kTGERNumElementsPerLeaf values. Internal
// nodes only store only value.
template <typename... Ts>
struct TGERNode {
  // Up to kTGERNUmElementsPerLeaf values.
  IntervalT* value_;
  Timestamp BST_mid_;  // Not the actual value: just used for traversals.
  TGERNode<IntervalT>* left_;
  TGERNode<IntervalT>* right_;
  Timestamp subtree_sz_;  // Size of the subtree of a node
                          // used as a part of a parallel
                          // optimization to speed up query times,
                          // 1 for a leaf node.
                          // For an example, see QueryParallelHelper
                          // which prevents cilk_spawns on nodes with
                          // fewer than or equal to k subtree_sz_.

  TGERNode(const std::tuple<Ts...>& value)
      : value_(value),
        BST_mid_(BSTField(value)),
        left_(nullptr),
        right_(nullptr),
        subtree_sz_(1) {}

  TGERNode() {}

  friend std::ostream& operator<<(std::ostream& os,
                                  const TGERNode<IntervalT>& root) {
    bool has_left_child = root.left_ != nullptr;
    bool has_right_child = root.right_ != nullptr;
    bool is_leaf = !has_left_child && !has_right_child;

    os << "{ intervals: { ";
    if (is_leaf) {
      for (int i = 0; i < root.subtree_sz_; ++i) {
        os << "(" << root.value_[i] << ") ";
      }
    } else {
      os << "(" << *(root.value_) << ")";
    }
    os << "}, BST_mid = " << root.BST_mid_
       << ", subtree_sz = " << root.subtree_sz_
       << ", has_left = " << has_left_child
       << ", has_right = " << has_right_child << "}";
    return os;
  }
};

/**
 * TGER: Temporal Graph Edge Registry, a Priority Search Tree (PST) inspired
 * index data structure.
 *
 * NOTE: Terminology is a bit confusing on PSTs, depending on what source you
 * rely on. For example, the "Computational Geometry - Algorithms and
 * Applications" book uses X as "priority" on a heap, and Y as a BST search
 * "key". Lars Arge's slides on PSTs uses the opposite: Y as "priority" on the
 * heap dimension, and X as a search "key" on the BST dimension.
 *
 * In our implementation, we adopt the "Computational Geometry - Algorithms and
 * Applications" book's terminology.  That is, we treat X (beginning of the
 * interval) as "priority" and Y (end of interval) as "key". When building the
 * tree, this means that we take the interval with the smallest priority (=X) to
 * as the root, and partition its left and right subtrees at the median key (=Y)
 * value.
 *
 * Update (Feb 2023): The whole "X" vs "Y" business was quite confusing. Rewrote
 * it instead to be more explicity about the "heap" and "BST" dimensions. Made
 * the code more generic so that it can accept both ways for either start time
 * or duration (end_time - start_time). Question for myself: do I actually want
 * to be storing "duration" on the tree instead of end_time? I know that during
 * my experiments I saw that end_time was a lot more oddly distributed than
 * end_time.
 */
template <int HEAP_FIELD, int BST_FIELD, typename... Ts>
class TGER {
 private:
  // FIXME: review usage of opt_nodes_ now that we're going hierarchical.
  TGERNode<IntervalT>* opt_nodes_;

  // The root of the TGER.
  TGERNode<IntervalT>* root_;

  // The number of intervals stored in this TGER.
  intT size_;

  // The number of elements stored per leaf node.
  intT elements_per_leaf_;

  // PMEM Allocator to store nodes onto Persistent Memory.
  std::optional<PMEMAlloc> pmem_alloc_;

  // Whether min or max heap.
  HeapType heap_type_;

  // Which predicate and stop condition to use for heap dimension (min vs max
  // heap).
  std::function<bool(Timestamp, Timestamp)> heap_predicate_;
  std::function<bool(Timestamp, Timestamp)> heap_stop_cond_;

  // Private default ctor: only allow TGERs to be created from input intervals.
  // TODO(jmf): Allow empty ctor if we support insertions/deletions to TGER.
  TGER(){};

  // Pointer to array of intervals and number of elements in the array.
  void Init(IntervalT* intervals, intT n) {
    CHECK(n != 0) << "Cannot build TGER for empty point set.";

    // NOTE: only the *nodes* are stored in persistent memory. Any intermediate
    // results (e.g., for queries or sorting) are still stored in DRAM. This is
    // intentional: we do not want to pay the cost of latency access for these
    // operations.
    //
    // TODO: error handling in case alloc fails. E.g., if PMEM fails, could
    // store on DRAM and vice-versa.
    if (pmem_alloc_.has_value()) {
      opt_nodes_ = pmem_alloc_->Allocate<TGERNode<IntervalT>>(n);
    } else {
      opt_nodes_ = newA(TGERNode<IntervalT>, n);
    }

    size_ = n;

    // Using std::sort (a lot slower).
    // std::sort(sorted_by_heap.begin(), sorted_by_heap.end(),
    // CmpByMinHeapDimension);

    // Using pbbs's sampleSort (parallel + efficient implementation).
    if (heap_type_ == HeapType::kMinHeap) {
      // sampleSort(sorted_by_heap, n, CmpByMinHeapDimension);
      sampleSort(intervals, n, CmpByMinHeapDimension_());
      heap_predicate_ = kMinHeapPredicate;
      heap_stop_cond_ = kMinHeapStopCond;
    } else if (heap_type_ == HeapType::kMaxHeap) {
      // sampleSort(sorted_by_heap, n, CmpByMaxHeapDimension);
      sampleSort(intervals, n, CmpByMaxHeapDimension_());
      heap_predicate_ = kMaxHeapPredicate;
      heap_stop_cond_ = kMaxHeapStopCond;
    } else {
      std::cerr << "ERROR: unknown heap predicate." << std::endl;
      exit(1);
    }
    Build(intervals, n);

    root_ = &opt_nodes_[0];
  }

  // Pointer to array of intervals and size.
  //
  // Assumption: sorted_by_heap is, well, sorted by heap dimension :)
  void Build(IntervalT* sorted_by_heap, intT n) {
    BuildHelper(sorted_by_heap, 0, n);
  }

  // Currently we have:
  //  "heap" dimension = beginning of the interval => "priority"
  //  "BST" dimension = end of the interval => "key"
  //
  // But we could have also assigned the start of the interval to the "BST"
  // dimension instead. Similarly, we could have configured the duration of the
  // interval (end-time - start-time) as the "heap" dimension.
  //
  // Recursive helper function that constructs the TGER. Algorithm:
  //
  // If set of points P is empty, then return an empty leaf. Otherwise:
  //
  //   p_min = point with smallest heap-coordinate
  //   BST_mid = median of BST-coordinate of remaining points
  //   P_below = all points with BST-coordinate less than BST_mid
  //   P_above = all points with BST-coordinate greater than BST_mid
  //
  // Root node of TGER is a point v with both conditions satisfied:
  //  - point(v) = p_min (stores the "point", or interval, in our case)
  //  - value(v) = BST_mid (stores the "mid" value of remaining points)
  //
  // Assumes no intervals share the same X or Y coordinate.
  // TODO(jmf): Simulate this by using composite numbers.
  void BuildHelper(IntervalT* sorted_by_heap, Timestamp start, Timestamp end) {
    // We no longer do the check below because it ends up being expensive.
    //    CHECK(start <= end) << "Cannot build TGER with invalid bounds";

    // end is always the end index + 1, therefore end - start is
    // always >= 1
    Timestamp size = end - start;
    Timestamp cur_nd_idx = start;
    auto& node = opt_nodes_[cur_nd_idx];
    node.subtree_sz_ = size;

    // std::cerr << time(NULL) << ": TGER -> size is " << size << std::endl;

    if (size == 0) {
      // Nothing to do here.
      return;
    }

    //    if (size % 10000 == 0) {
    //      std::cerr << time(NULL) << ": " << size << " intervals remaining."
    //                << std::endl;
    //    }

    // Each leaf node stores up to kTGERNumElementsPerLeaf. We decide whether
    // this is a leaf node or not based on how many intervals are left at this
    // point.
    //
    // FIXME(jmftrindade): revisit this allocation here, do we actually need it?
    if (size <= elements_per_leaf_) {
      // Allocate chunk using DRAM or PMEM as appropriate.
      if (pmem_alloc_.has_value()) {
        node.value_ = pmem_alloc_->Allocate<IntervalT>(size);
      } else {
        node.value_ = newA(IntervalT, size);
      }

      // And now store the intervals.
      // TODO(jmftrindade): use std::copy_n, as it's faster.
      for (intT i = 0; i < size; ++i) {
        node.value_[i] = sorted_by_heap[cur_nd_idx + i];
      }

      // Even though each leaf stores multiple values, it still only has one Y
      // mid-point, and only two neighboring nodes, both of which are empty.
      //
      // Convention: for leaf nodes, the "mid" value doesn't really matter, so
      // we just get the first entry of the array.
      node.BST_mid_ = BSTField(sorted_by_heap[cur_nd_idx]);
      node.left_ = nullptr;
      node.right_ = nullptr;
      return;
    }

    // Otherwise we're dealing with internal nodes, so the original algorithm
    // applies:

    // Get interval with smallest "heap" dimension value, and "remove" it from
    // array. Internal nodes only store a single interval value, whereas leaves
    // store multiple vaues.
    IntervalT p_min(sorted_by_heap[cur_nd_idx]);

    // Feb 2022: Found jemalloc deallocate issue for large datasets (over 150M
    // vertices). Suspect same cause for thread-safe hist#Add parallel calls
    // (see TemporalGraph.h).
    //
    // Possibly related:
    // https://github.com/jemalloc/jemalloc/issues/1860
    // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
    //
    // FIXME: is there a better way to handle this allocation? If we know ahead
    // of time how many nodes we have on this tree anyway, why not prealloc
    // instead?
    node.value_ = new IntervalT();
    *(node.value_) = p_min;
    start++;

    // At this point, start has already been updated to point to the "remaining
    // points". The only thing we need to do now is to get the median value of
    // the "BST" coordinate from the remaining points.
    //
    // Unfortunately we need a copy of sorted_by_heap for this for the following
    // reasons:
    //
    // 1) nth_element does not preserve the original order
    //
    // 2) cannot count on multiple threads sorting these things in parallel
    intT n = end - start;
    IntervalT* remaining = newA(IntervalT, n);
    std::copy_n(&sorted_by_heap[start], n, remaining);

    intT mid_idx = n / 2;

    // std::nth_element implements quick_select + median of medians (see why not
    // gnu_parallel version in "fast_median.cc" benchmark).
    //
    // Keep in mind that once we apply this operation, the previous order is not
    // preserved, so we'd have to sort it back again?
    std::nth_element(remaining, remaining + mid_idx, remaining + n,
                     CmpByBSTDimension);

    // Find median BST coordinate.
    const Timestamp pivot = BSTField(remaining[mid_idx]);

    // Number of elements strictly smaller than pivot.
    intT less_count = 0;

    for (intT i = 0; i < n; ++i) {
      if (BSTField(sorted_by_heap[start + i]) < pivot) {
        ++less_count;
      }
    }

    // Distribute ties between left and right.
    // The left subtree must contain exactly mid_idx elements.
    intT ties_left = mid_idx - less_count;

    intT left_pos = 0;
    intT right_pos = mid_idx;

    // Reuse 'remaining' as temporary partition storage.
    // Iterating over the original heap-sorted array preserves
    // heap order within both subtrees.
    for (intT i = 0; i < n; ++i) {
      const IntervalT& e = sorted_by_heap[start + i];
      const Timestamp key = BSTField(e);

      if (key < pivot || (key == pivot && ties_left > 0)) {
        remaining[left_pos++] = e;

        if (key == pivot) {
          --ties_left;
        }
      } else {
        remaining[right_pos++] = e;
      }
    }

    CHECK_EQ(left_pos, mid_idx);
    CHECK_EQ(right_pos, n);

    // Copy balanced partition back to the original array.
    std::copy_n(remaining, n, sorted_by_heap + start);

    Timestamp left_lower = start;
    Timestamp left_upper = start + mid_idx;

    Timestamp right_lower = left_upper;
    Timestamp right_upper = end;

    node.BST_mid_ = pivot;
    node.left_ = nullptr;
    node.right_ = nullptr;

    free(remaining);

    // As is tradition: always check first to see if it's advantageous to do
    // this in parallel.
    //
    // TODO(jmftrindade): Run a quick and dirty "profiler" to see at which point
    // parallelizing is actually advantageous. Can do this with a simple "app"
    // that plots runtime of serial vs parallel access of an array (it doesn't
    // get any easier than that, I suppose). Similar to what I do in
    // src/apps/array_copy.cc
    if (size >= kTuningGrainSize) {
      cilk_spawn BuildHelper_RecurseHelper(sorted_by_heap, &(node.left_),
                                           left_lower, left_upper);
      BuildHelper_RecurseHelper(sorted_by_heap, &(node.right_), right_lower,
                                right_upper);
      cilk_sync;
    } else {
      BuildHelper_RecurseHelper(sorted_by_heap, &(node.left_), left_lower,
                                left_upper);
      BuildHelper_RecurseHelper(sorted_by_heap, &(node.right_), right_lower,
                                right_upper);
    }
  }

  // Recursion helper: makes it a little easier to see what's going on.
  void BuildHelper_RecurseHelper(IntervalT* sorted_by_heap,
                                 TGERNode<IntervalT>** node, Timestamp lower,
                                 Timestamp upper) {
    if (lower >= upper) {
      return;
    }
    BuildHelper(sorted_by_heap, lower, upper);
    *node = &opt_nodes_[lower];
  }

  // Input: The root of a subtree and a query value 'heap_bound'.
  // Output:
  // 1) If TGER is min heap: all points in the subtree with heap-coordinate at
  // most 'heap bound'.
  // 2) If TGER is max heap: all points in the subtree with heap-coordinate at
  // least 'heap bound'.
  //
  // Reports in O(1 + k_v) time all points in the subtree rooted at root whose
  // heap-coordinate satisfies the conditions above, and where k_v is the number
  // of reported points.
  void ReportInSubtree(TGERNode<IntervalT>* root,
                       std::vector<IntervalT>& results,
                       Timestamp heap_bound) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        if (heap_predicate_(HeapField(intervals[i]), heap_bound)) {
          results.push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (heap_predicate_(HeapField(interval), heap_bound)) {
        results.push_back(interval);
      }
    }
    if (results.size() > 0) {
      ReportInSubtree(root->left_, results, heap_bound);
      ReportInSubtree(root->right_, results, heap_bound);
    }
  }

  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  void QueryHelper(TGERNode<IntervalT>* root, std::vector<IntervalT>& results,
                   Timestamp heap_bound, Timestamp min_BST,
                   Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        // We need to recheck heap field for leaf nodes because the remaining
        // elements in the array stored in the leaf node may have a heap value
        // greater than max_heap.
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          results.push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // No need to recheck heap field for internal nodes, as heap value is
      // already guaranteed to be less than max_heap.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        results.push_back(interval);
      }
    }

    // Recurse on left subtree.
    if (min_BST <= root->BST_mid_) {
      QueryHelper(root->left_, results, heap_bound, min_BST, max_BST);
    }

    if (root->BST_mid_ <= max_BST) {
      QueryHelper(root->right_, results, heap_bound, min_BST, max_BST);
    }
  }

  // IntervalT* is both the key, and the entry. This is because ndHash can  only
  // hash 4, 8 or 16bit values. So we use the object's address as key, and also
  // as entry.
  struct HashInterval {
    typedef IntervalT* eType;
    typedef IntervalT* kType;

    eType empty() { return nullptr; }

    kType getKey(eType v) { return v; }

    size_t hash(kType s) { return reinterpret_cast<size_t>(s); }

    int cmp(kType lhs, kType rhs) {
      return (lhs > rhs) ? 1 : ((lhs == rhs) ? 0 : -1);
    }

    bool replaceQ(eType lhs, eType rhs) { return 0; }
  };

  // Calculate the balance factor of the subtree rooted at this node.
  // The balance factor is defined as the difference in height between the left
  // and right subtrees.
  // A negative balance factor indicates that the left subtree is taller than
  // the right subtree.
  // A positive balance factor indicates that the right subtree is taller than
  // the left subtree.
  // A balance factor of 0 indicates that the left and right subtrees are the
  // same height.
  intT BalanceFactorHelper(TGERNode<IntervalT>* root) const {
    if (root == nullptr) {
      return 0;
    }
    return HeightHelper(root->right_) - HeightHelper(root->left_);
  }

  // Calculate the height of the subtree rooted at this node.
  // The height of a tree is the length of the longest path from the root to a
  // leaf.
  intT HeightHelper(TGERNode<IntervalT>* root) const {
    if (root == nullptr) {
      return 0;
    }
    return std::max(HeightHelper(root->left_), HeightHelper(root->right_)) + 1;
  }

  // Helper for parallel query implementation: count the number of results so
  // that we can preallocate parallel hash map of that size.
  //
  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: Number of points lying in the range.
  intT CountResultsParallelHelper(TGERNode<IntervalT>* root,
                                  Timestamp heap_bound, Timestamp min_BST,
                                  Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return 0;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return 0;
    }

    // Count the intervals stored under the currently visited node.
    intT nodes_count = 0;

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        // We need to recheck heap field for leaf nodes.
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          nodes_count++;
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // No need to recheck heap field value for internal nodes, as heap value
      // is already guaranteed to be less than max_heap.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        nodes_count++;
      }
    }

    // TODO: This section below is ignoring the grain size, need to update it.
    intT left_count = 0;
    if (min_BST <= root->BST_mid_) {
      left_count = cilk_spawn CountResultsParallelHelper(
          root->left_, heap_bound, min_BST, max_BST);
    }
    intT right_count = 0;
    if (root->BST_mid_ <= max_BST) {
      right_count = CountResultsParallelHelper(root->right_, heap_bound,
                                               min_BST, max_BST);
    }
    cilk_sync;

    return nodes_count + left_count + right_count;
  }

  // Helper for parallel query implementation: count the number of results so
  // that we can preallocate parallel hash map of that size.
  //
  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: Number of points lying in the range.
  void CountResultsParallelHelper(TGERNode<IntervalT>* root,
                                  intT* worker_results, Timestamp heap_bound,
                                  Timestamp min_BST, Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return;
    }

    // Count the intervals stored under the currently visited node.
    intT nodes_count = 0;

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        // We need to recheck heap field value for leaf nodes.
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          worker_results[__cilkrts_get_worker_number()] += 1;
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // No need to recheck heap field value for internal nodes, as heap value
      // is already guaranteed to be less than max_heap.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        worker_results[__cilkrts_get_worker_number()] += 1;
      }
    }

    // TODO: This section below is ignoring the grain size, need to update it.
    // left subtree
    if (min_BST <= root->BST_mid_) {
      cilk_spawn CountResultsParallelHelper(root->left_, worker_results,
                                            heap_bound, min_BST, max_BST);
    }
    // right subtree
    if (root->BST_mid_ <= max_BST) {
      CountResultsParallelHelper(root->right_, worker_results, heap_bound,
                                 min_BST, max_BST);
    }
    cilk_sync;
  }

  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  void QueryParallelHelper(TGERNode<IntervalT>* root,
                           Table<HashInterval, intT>* results_table,
                           Timestamp heap_bound, Timestamp min_BST,
                           Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        // We need to recheck heap field value for leaf nodes.
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          results_table->insert(&intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // No need to recheck heap field value for internal nodes, as heap value
      // is already guaranteed to be less than max_heap.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        results_table->insert(root->value_);
      }
    }

    // Searches on right subtree spawn new parallel tasks.
    if ((min_BST <= root->BST_mid_) && (root->BST_mid_ <= max_BST)) {
      if ((root->subtree_sz_ > kTuningGrainSize)) {
        cilk_spawn QueryParallelHelper(root->left_, results_table, heap_bound,
                                       min_BST, max_BST);
      } else {
        QueryParallelHelper(root->left_, results_table, heap_bound, min_BST,
                            max_BST);
      }
      QueryParallelHelper(root->right_, results_table, heap_bound, min_BST,
                          max_BST);
      cilk_sync;
    } else if (min_BST <= root->BST_mid_) {
      QueryParallelHelper(root->left_, results_table, heap_bound, min_BST,
                          max_BST);
    } else if (root->BST_mid_ <= max_BST) {
      QueryParallelHelper(root->right_, results_table, heap_bound, min_BST,
                          max_BST);
    }
  }

  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  // XXX: COPY PASTA FROM PARALLEL HELPER
  void QueryParallelLocalArraysHelper(TGERNode<IntervalT>* root,
                                      std::vector<IntervalT>** results_table,
                                      Timestamp heap_bound, Timestamp min_BST,
                                      Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      // We need to recheck max_heap in the case of leaf nodes.
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          results_table[__cilkrts_get_worker_number()]->push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // For internal nodes, no need to recheck heap field because heap value is
      // necessarily larger.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        results_table[__cilkrts_get_worker_number()]->push_back(interval);
      }
    }
    /*
        // Searches on left subtree spawn new parallel tasks.
        if (min_BST <= root->BST_mid_) {
          if (root->subtree_sz_ > kTuningGrainSize) {
            cilk_spawn QueryParallelLocalArraysHelper(root->left_,
       results_table, heap_bound, min_BST, max_BST); } else {
            QueryParallelLocalArraysHelper(root->left_, results_table,
       heap_bound, min_BST, max_BST);
          }
        }

        if (root->BST_mid_ <= max_BST) {
          QueryParallelLocalArraysHelper(root->right_, results_table,
       heap_bound, min_BST, max_BST);
        }
        cilk_sync;
    */

    if ((min_BST <= root->BST_mid_) && (root->BST_mid_ <= max_BST)) {
      if ((root->subtree_sz_ > kTuningGrainSize)) {
        cilk_spawn QueryParallelLocalArraysHelper(root->left_, results_table,
                                                  heap_bound, min_BST, max_BST);
      } else {
        QueryParallelLocalArraysHelper(root->left_, results_table, heap_bound,
                                       min_BST, max_BST);
      }
      QueryParallelLocalArraysHelper(root->right_, results_table, heap_bound,
                                     min_BST, max_BST);
      cilk_sync;
    } else if (min_BST <= root->BST_mid_) {
      QueryParallelLocalArraysHelper(root->left_, results_table, heap_bound,
                                     min_BST, max_BST);
    } else if (root->BST_mid_ <= max_BST) {
      QueryParallelLocalArraysHelper(root->right_, results_table, heap_bound,
                                     min_BST, max_BST);
    }
  }

  // Print TGER using in-order traversal.
  void PrintInOrder(std::ostream& os, TGERNode<IntervalT>* root,
                    intT level) const {
    if (root == nullptr) {
      return;
    }

    PrintInOrder(os, root->left_, level + 1);
    for (intT i = 0; i < level; i++) {
      os << "**";
    }
    os << " " << *root << std::endl;
    PrintInOrder(os, root->right_, level + 1);
  }

  // Used by pbbs::sampleSort for MIN heap.
  struct CmpByMinHeapDimension_ {
    bool operator()(const IntervalT& lhs, const IntervalT& rhs) {
      return HeapField(lhs) < HeapField(rhs);
    }
  };

  // Used by pbbs::sampleSort for MAX heap.
  struct CmpByMaxHeapDimension_ {
    bool operator()(const IntervalT& lhs, const IntervalT& rhs) {
      return HeapField(lhs) > HeapField(rhs);
    }
  };

  // Used by pbbs::sampleSort.
  struct CmpByBSTDimension_ {
    bool operator()(const IntervalT& lhs, const IntervalT& rhs) {
      return BSTField(lhs) < BSTField(rhs);
    }
  };

  // Used by stl (e.g., std::sort, std::nth_element).
  static bool CmpByBSTDimension(const IntervalT& lhs, const IntervalT& rhs) {
    return BSTField(lhs) < BSTField(rhs);
  }

 public:
  // Represents the type of object stored by this TGER. Should be used by
  // outer containers of TGERs that need to specify custom allocators for its
  // internal nodes. E.g.,:
  //
  // using P = TGER<IntervalT>
  // std::map<key_t, P, std::allocator<P::value_type>>
  //
  // See more usage examples in TemporalGraph
  typedef TGERNode<IntervalT> value_type;

  // Builds the TGER from array of input intervals and size.
  explicit TGER(IntervalT* intervals, intT n,
                HeapType heap_type = HeapType::kMinHeap,
                const std::optional<PMEMAlloc>& pmem_alloc = std::nullopt,
                intT elements_per_leaf = kTGERNumElementsPerLeaf)
      : opt_nodes_(nullptr),
        root_(nullptr),
        size_(0),
        heap_type_(heap_type),
        pmem_alloc_(pmem_alloc),
        elements_per_leaf_(elements_per_leaf) {
    Init(intervals, n);
  }

  /*
  // FIXME: jemalloc segfaults on PMEMAlloc::Free.
  //
  // Related:
  // https://github.com/memkind/memkind/issues/63
  // https://github.com/memkind/memkind/issues/683
  ~TGER() {
    if (opt_nodes_ != nullptr) {
      if (pmem_alloc_.has_value()) {
        pmem_alloc_->Free<TGERNode<IntervalT>>(opt_nodes_);
      } else {
        free(opt_nodes_);
      }
    }
  }
  */

  intT Size() const { return size_; }

  // Calculate the height of this tree.
  // The height of a tree is the length of the longest path from the root to a
  // leaf.
  // The height of a leaf is 1.
  // The height of an empty tree is 0.
  // The height of a tree with only a root is 1.
  // The height of a tree with only a root and a left child is 2.
  // The height of a tree with only a root and a right child is 2.
  intT Height() const { return HeightHelper(root_); }

  // Calculate the balance factor of this tree.
  intT BalanceFactor() const { return BalanceFactorHelper(root_); }

  // TODO: make it private; just public now for testing.
  std::vector<IntervalT> ReportInTree(Timestamp heap_bound) {
    std::vector<IntervalT> intervals;
    ReportInSubtree(root_, intervals, heap_bound);

    return intervals;
  }

  // draws the entire contents of the tree
  void Draw() { DrawHelper(root_, 0, 'S'); }

  void DrawBSTDimension() { DrawHelper<BST_FIELD>(root_, 0, 'S'); }

  void DrawHeapDimension() { DrawHelper<HEAP_FIELD>(root_, 0, 'S'); }
  uint64_t AllocatedBytes() const {
  const uint64_t n = static_cast<uint64_t>(size_);

  return sizeof(*this) +
         n * sizeof(TGERNode<IntervalT>) +
         n * sizeof(IntervalT);
}

  // draw helper: in-order traversal
  template <std::size_t I = 0>
  void DrawHelper(TGERNode<IntervalT>* root, intT level, char side) {
    if (root == nullptr) {
      return;
    }

    DrawHelper<I>(root->left_, level + 1, 'L');

    for (intT i = 0; i < level; i++) {
      std::cerr << "--";
    }
    std::cerr << " (" << side << ")";

    // Drawing strategy depends on whether this is an internal or leaf node.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    if (is_leaf) {
      std::cerr << " leaf: [ ";
      for (intT i = 0; i < root->subtree_sz_; i++) {
        if (I == HEAP_FIELD || I == BST_FIELD) {
          const IntervalT& val = root->value_[i];
          // auto d = std::get<dimension>(val);
          std::cerr << std::get<I>(val) << " ";
        } else {
          std::cerr << root->value_[i] << " ";
        }
      }
      std::cerr << "]\n";
    } else {
      std::cerr << " node: (";
      if (I == HEAP_FIELD || I == BST_FIELD) {
        const IntervalT& val = *(root->value_);
        // auto d = std::get<I>(val);
        std::cerr << std::get<I>(val);
      } else {
        std::cerr << *(root->value_);
      }
      std::cerr << "), BST_mid_: " << root->BST_mid_ << "\n";
    }

    DrawHelper<I>(root->right_, level + 1, 'R');
  }

  // NOTE:
  //  "heap" dimension => start of interval
  //  "BST" dimension => end of interval
  //
  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  std::vector<IntervalT> Query(Timestamp heap_bound, Timestamp min_BST,
                               Timestamp max_BST) {
    //    serial_query_vec_init_t.start();
    std::vector<IntervalT> intervals;
    intervals.reserve(size_);  // FIXME: why? should be CountResults()?
    //    serial_query_vec_init_t.stop();

    //    serial_query_t.start();
    QueryHelper(root_, intervals, heap_bound, min_BST, max_BST);
    //    serial_query_t.stop();

    //    serial_query_vec_init_t.reportTotal("init vec of intervals");
    //    serial_query_t.reportTotal("query");

    return intervals;
  }

  // NOTE (as of Feb 2023):
  //   beginning of interval => "priority" for "heap" dimension
  //   end of interval => search "key" for "BST" dimension
  //
  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  std::vector<IntervalT> QueryParallel(Timestamp heap_bound, Timestamp min_BST,
                                       Timestamp max_BST) {
    // Allocate a parallel hash table for the number of matches.
    //    count_t.start();
    intT num_results = CountResults(heap_bound, min_BST, max_BST);
    //    count_t.stop();

    //    partable_alloc_t.start();
    using ParTable = Table<HashInterval, intT>;
    ParTable* results_table = new ParTable(num_results, HashInterval(), 1);
    //    partable_alloc_t.stop();

    //    query_t.start();
    QueryParallelHelper(root_, results_table, heap_bound, min_BST, max_BST);
    //    query_t.stop();

    //    std::cerr << "ndhash table #entries = " << results_table->m
    //              << ", bytes = " << results_table->mem_size() << std::endl;

    // Extract results from parallel hash table.
    //    vec_alloc_t.start();
    std::vector<IntervalT> results(num_results);
    //    vec_alloc_t.stop();

    //    extract_t.start();
    _seq<IntervalT*> entries = results_table->entries();
    //    extract_t.stop();

    //    std::cerr << "_seq #entries = " << entries.n
    //              << ", bytes = " << entries.mem_size() << std::endl;

    //    deref_t.start();
    granular_for(i, 0, entries.n, (entries.n > kTuningGrainSize), {
      IntervalT* interval_ptr = reinterpret_cast<IntervalT*>(entries.A[i]);

      // It is thread-safe to modify already existing elements in std::vector.
      // https://en.cppreference.com/w/cpp/container#Thread_safety
      results[i] = *interval_ptr;
    });
    //    deref_t.stop();
    /*
        count_t.reportTotal("count results");
        partable_alloc_t.reportTotal("allocate ndHash table");
        query_t.reportTotal("query");
        vec_alloc_t.reportTotal("allocate vector");
        extract_t.reportTotal("extract entries as _seq");
        deref_t.reportTotal("deref for all intervalT*");
    */
    results_table->clear();
    delete results_table;

    return results;
  }

  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  // Output: All points lying in the range.
  std::vector<IntervalT> QueryParallelLocalArrays(Timestamp heap_bound,
                                                  Timestamp min_BST,
                                                  Timestamp max_BST) {
    /*
        // XXX: use serial version if our tree is super tiny.
        if (size_ <= kTuningGrainSize * __cilkrts_get_nworkers()) {
          return Query(heap_bound, min_BST, max_BST);
        }
    */
    /*
    // XXX: use serial version if the number of results is small.
    intT n_results = CountResults(heap_bound, min_BST, max_BST);
    if (n_results < kTuningGrainSize * __cilkrts_get_nworkers()) {
      return Query(heap_bound, min_BST, max_BST);
    }
    */

    // std::cerr << "alignment = " << cilk::internal::align_of<IntervalT>::value
    // << std::endl;

    // Array of vectors stores the results of each individual worker.
    // TODO: play around with the number of workers.
    size_t num_partitions = __cilkrts_get_nworkers();
#ifdef PERF_DEBUG
    par_init_t.start();
#endif
    std::vector<IntervalT>** results_table =
        newA(std::vector<IntervalT>*, num_partitions);
    // For better load balancing amongst the number of specified workers.
    for (size_t i = 0; i < num_partitions; i++) {
      results_table[i] = new std::vector<IntervalT>();
    }
#ifdef PERF_DEBUG
    par_init_t.stop();

    par_query_t.start();
#endif
    QueryParallelLocalArraysHelper(root_, results_table, heap_bound, min_BST,
                                   max_BST);
#ifdef PERF_DEBUG
    par_query_t.stop();
#endif
    // Merge results and return single vector: version with std::move.
    /*
        intT num_results = CountResults(heap_bound, min_BST, max_BST);
        std::vector<IntervalT> results;
        results.reserve(num_results);
        for (size_t i = 0; i < num_partitions; i++) {
          std::vector<IntervalT>& v = results_table[i];
          std::move(v.begin(), v.end(), std::back_inserter(results));
        }
    */

#ifdef PERF_DEBUG
    par_merge_init_t.start();
#endif
    // Merge results and return single vector: version with prefix sum.
    intT* offsets = newA(intT, num_partitions);

    // For better load balancing amongst the number of specified workers.
    for (size_t i = 0; i < num_partitions; i++) {
      offsets[i] = results_table[i]->size();
    }
#ifdef PERF_DEBUG
    par_merge_init_t.stop();

    par_merge_psum_t.start();
#endif
    // Build prefix sums.
    intT num_results = ::sequence::plusReduce(offsets, num_partitions);
    ::sequence::plusScan(offsets, offsets, num_partitions);
    std::vector<IntervalT> results(
        num_results);  // FIXME: expensive init (use newA instead?)
#ifdef PERF_DEBUG
    par_merge_psum_t.stop();

    par_merge_t.start();
#endif
    // For better load balancing amongst the number of specified workers.
    for (size_t i = 0; i < num_partitions; i++) {
      std::vector<IntervalT>& v = *results_table[i];
      auto m = v.size();
      granular_for(j, 0, m, (m > kTuningGrainSize),
                   { results[offsets[i] + j] = v[j]; });
    }
#ifdef PERF_DEBUG
    par_merge_t.stop();
#endif
/*
    for (size_t i = 0; i < num_partitions; i++) {
      std::cerr << "partition #" << i << " count = ";
      if (results_table[i] == nullptr) {
        std::cerr << 0;
      } else {
        std::cerr << results_table[i]->size();
      }
      std::cerr << std::endl;
    }
*/
#ifdef PERF_DEBUG
    par_free_t.start();
#endif
    // For better load balancing amongst the number of specified workers.
    for (size_t i = 0; i < num_partitions; i++) {
      delete results_table[i];
    }
    free(results_table);
#ifdef PERF_DEBUG
    par_free_t.stop();

    par_init_t.reportTotal("par_init");
    par_query_t.reportTotal("par_query");
    par_merge_init_t.reportTotal("par_merge_init");
    par_merge_psum_t.reportTotal("par_merge_psum");
    par_merge_t.reportTotal("par_merge");
    par_free_t.reportTotal("par_free");
#endif

    return results;
  }

  // NOTE:
  //   start_time => "heap" (AKA "priority")
  //   end_time => "BST" (AKA "key")
  //
  // Version of "Query" that does not return any results, and instead calls the
  // specified function on all edges that satisfy input 3-sided query. Used
  // by TemporalEdgeMap.
  //
  // Input: A 3-sided range query unbounded to the left in the following
  // configuration:
  //  1) If TGER is a min heap: (-INF, heap_bound] x [min_BST, max_BST]
  //  2) If TGER is a max heap: [heap_bound, +INF) x [min_BST, max_BST]
  template <class F, class G>
  void ApplyFunction(long vertex_id, F& f, G& g, Timestamp heap_bound,
                     Timestamp min_BST, Timestamp max_BST) const {
    ApplyFunctionHelper(vertex_id, f, g, root_, heap_bound, min_BST, max_BST);
  }

  template <class F, class G>
  void ApplyFunctionHelper(long vertex_id, F& f, G& g,
                           TGERNode<IntervalT>* root, Timestamp heap_bound,
                           Timestamp min_BST, Timestamp max_BST) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    IntervalT first_interval;
    if (is_leaf) {
      first_interval = root->value_[0];
    } else {
      first_interval = *(root->value_);
    }

    // Nothing interesting will exist in this branch.
    if (heap_stop_cond_(HeapField(first_interval), heap_bound)) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      // We need to recheck max_heap in the case of leaf nodes.
      for (intT i = 0; i < root->subtree_sz_; ++i) {
        if (heap_predicate_(HeapField(intervals[i]), heap_bound) &&
            BSTField(intervals[i]) >= min_BST &&
            BSTField(intervals[i]) <= max_BST) {
          // XXX: this knows that it is being called by a graph... oh, the
          // things we do for performance!
          auto interval = intervals[i];
          auto ngh = Vertex(interval);
          auto start_time = StartTime(interval);
          auto end_time = EndTime(interval);
          auto weight = Weight(interval);

          if (f.cond(ngh)) {
            auto m =
                f.updateAtomic(vertex_id, ngh, weight, start_time, end_time);
            g(ngh, m);
          }
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      // For internal nodes, no need to recheck heap field because heap value is
      // necessarily larger.
      if (min_BST <= BSTField(interval) && BSTField(interval) <= max_BST) {
        // XXX: this knows that it is being called by a graph... oh, the things
        // we do for performance!
        auto ngh = Vertex(interval);
        auto start_time = StartTime(interval);
        auto end_time = EndTime(interval);
        auto weight = Weight(interval);

        if (f.cond(ngh)) {
          auto m = f.updateAtomic(vertex_id, ngh, weight, start_time, end_time);
          g(ngh, m);
        }
      }
    }
    /*
        // Searches on left subtree spawn new parallel tasks.
        if (min_BST <= root->BST_mid_) {
          if (root->subtree_sz_ > kTuningGrainSize) {
            cilk_spawn ApplyFunctionHelper(f, g, root->left_, heap_bound,
  min_BST, max_BST); } else { ApplyFunctionHelper(f, g, root->left_, heap_bound,
       min_BST, max_BST);
          }
        }

        if (root->BST_mid_ <= max_BST) {
          ApplyFunctionHelper(f, g, root->right_, heap_bound, min_BST, max_BST);
        }
        cilk_sync;
    */

    // Recurse.
    // TODO: are we actually getting all paralellism we need here?
    if ((min_BST <= root->BST_mid_) && (root->BST_mid_ <= max_BST)) {
      if ((root->subtree_sz_ > kTuningGrainSize)) {
        cilk_spawn ApplyFunctionHelper<F, G>(vertex_id, f, g, root->left_,
                                             heap_bound, min_BST, max_BST);
      } else {
        ApplyFunctionHelper<F, G>(vertex_id, f, g, root->left_, heap_bound,
                                  min_BST, max_BST);
      }
      ApplyFunctionHelper<F, G>(vertex_id, f, g, root->right_, heap_bound,
                                min_BST, max_BST);
      cilk_sync;
    } else if (min_BST <= root->BST_mid_) {
      ApplyFunctionHelper<F, G>(vertex_id, f, g, root->left_, heap_bound,
                                min_BST, max_BST);
    } else if (root->BST_mid_ <= max_BST) {
      ApplyFunctionHelper<F, G>(vertex_id, f, g, root->right_, heap_bound,
                                min_BST, max_BST);
    }
  }

  // Used by clients when deciding whether to use additional level of
  // parallelism.
  intT CountResults(Timestamp heap_bound, Timestamp min_BST,
                    Timestamp max_BST) {
    return CountResultsParallelHelper(root_, heap_bound, min_BST, max_BST);
  }

  // Used by clients when deciding whether to use additional level of
  // parallelism.
  //
  // Implementation using an array for local workers to update, and then prefix
  // sum.
  intT CountResultsWithArray(Timestamp heap_bound, Timestamp min_BST,
                             Timestamp max_BST) {
    size_t n_workers = __cilkrts_get_nworkers();
    intT* worker_results = newA(intT, n_workers);
    for (size_t i = 0; i < n_workers; ++i) {
      worker_results[i] = 0;
    }

    CountResultsParallelHelper(root_, worker_results, heap_bound, min_BST,
                               max_BST);
    intT n_results = ::sequence::plusReduce(worker_results, n_workers);

    return n_results;
  }

  // Returns lvalue reference to the heap field of the interval.
  inline static const Timestamp& HeapField(const IntervalT& interval) {
    return std::get<HEAP_FIELD>(interval);
  }

  // Returns lvalue reference to the BST field of the interval.
  inline static const Timestamp& BSTField(const IntervalT& interval) {
    return std::get<BST_FIELD>(interval);
  }

  friend std::ostream& operator<<(std::ostream& os, const TGER& tree) {
    tree.PrintInOrder(os, tree.root_, 0);
    return os;
  }
};  // namespace core

}  // namespace core

#endif  // CORE_TGER_H_
