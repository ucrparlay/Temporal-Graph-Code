#ifndef CORE_PST_H_
#define CORE_PST_H_

#include "core/Interval.h"
#include "core/PMEMAlloc.h"
#include "core/TuningConstants.h"
#include "core/util.h"

#include <algorithm>
#include <iostream>
#include <parallel/algorithm>
#include <type_traits>
#include <vector>
#include <optional>

#include "cilk/cilk.h"
#include "cilk/cilk_api.h"
#include "cilk/reducer_opadd.h"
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

// Joana: Nov 9th 2021, complete rewrite.  What we want here instead is to
// have the start time as "BST" (or "key"), and the duration of the interval as
// the "heap" (or "priority").

// TODO(Joana): possible optimization, have each leaf instead store up to this
// many values. Block size for "multi-node" leaves.
const size_t kPSTNumElementsPerLeaf = 256;

// Default impl needed so that we can specialize it.
template <typename IntervalType>
struct PSTNode {};

// Each PST node contains an interval and pointers to its children.
template <template <typename, typename> class IntervalType, class IntType,
          class PayloadType>
struct PSTNode<IntervalType<IntType, PayloadType>> {
  using IntervalT = IntervalType<IntType, PayloadType>;

  // Up to kPSTNUmElementsPerLeaf values.
  IntervalT* value_;
  IntType y_mid_;  // Not the actual value: just used for traversals.
  PSTNode* left_;
  PSTNode* right_;
  IntType subtree_sz_;  // Size of the subtree of a node
                        // used as a part of a parallel
                        // optimization to speed up query times,
                        // 1 for a leaf node.
                        // For an example, see QueryParallelHelper
                        // which prevents cilk_spawns on nodes with
                        // fewer than or equal to k subtree_sz_.

  PSTNode<IntervalT>(const IntervalT& value)
      : value_(value),
        y_mid_(value.Y()),
        left_(nullptr),
        right_(nullptr),
        subtree_sz_(1) {}

  PSTNode<IntervalT>() {}

  friend std::ostream& operator<<(std::ostream& os, const PSTNode& root) {
    bool has_left_child = root.left_ != nullptr;
    bool has_right_child = root.right_ != nullptr;
    bool is_leaf = !has_left_child && !has_right_child;

    os << "{ intervals: { ";
    if (is_leaf) {
      for (size_t i = 0; i < root.subtree_sz_; ++i) {
        os << "(" << root.value_[i] << ") ";
      }
    } else {
      os << "(" << *(root.value_) << ")";
    }
    os << "}, y_mid = " << root.y_mid_ << ", subtree_sz = " << root.subtree_sz_
       << ", has_left = " << has_left_child
       << ", has_right = " << has_right_child << "}";
    return os;
  }
};

/**
 * A Priority Search Tree.
 *
 * NOTE: Terminology is a bit confusing, depending on what source you rely on.
 * For example, the "Computational Geometry - Algorithms and Applications" book
 * uses X as "priority" and Y as "key". Lars Arge's slides on PSTs uses the
 * opposite: Y as "priority" and X as "key".
 *
 * In our implementation, we adopt the "Computational Geometry - Algorithms and
 * Applications" book's terminology.  That is, we treat X (beginning of the
 * interval) as "priority" and Y (end of interval) as "key". When building the
 * tree, this means that we take the interval with the smallest priority (=X) to
 * as the root, and partition its left and right subtrees at the median key (=Y)
 * value.
 */
// Default impl needed so that we can specialize it below.
template <typename IntervalType>
class PST {};

template <template <typename, typename> class IntervalType, class IntType,
          class PayloadType>
class PST<IntervalType<IntType, PayloadType>> {
  using IntervalT = IntervalType<IntType, PayloadType>;

 private:
  // FIXME: review usage of opt_nodes_ now that we're going hierarchical.
  PSTNode<IntervalT>* opt_nodes_;

  // The root of the PST.
  PSTNode<IntervalT>* root_;

  // The number of intervals stored in this PST.
  size_t size_;

  // PMEM Allocator to store nodes onto Persistent Memory.
  std::optional<PMEMAlloc> pmem_alloc_;

  // Private default ctor: only allow PSTs to be created from input intervals.
  // TODO(jmf): Allow empty ctor if we support insertions/deletions to PST.
  PST(){};

  static bool cmp(const IntervalT& i, const IntervalT& j) {
    return i.Y() < j.Y();
  }

  void Init(const std::vector<IntervalT>& intervals) {
    CHECK(intervals.size() != 0) << "Cannot build PST for empty point set.";

    // NOTE: only the *nodes* are stored in persistent memory. Any intermediate
    // results (e.g., for queries or sorting) are still stored in DRAM. This is
    // intentional: we do not want to pay the cost of latency access for these
    // operations.
    //
    // TODO: error handling in case alloc fails. E.g., if PMEM fails, could
    // store on DRAM and vice-versa.
    if (pmem_alloc_.has_value()) {
      opt_nodes_ = pmem_alloc_->Allocate<PSTNode<IntervalT>>(intervals.size());
    } else {
      opt_nodes_ = newA(PSTNode<IntervalT>, intervals.size());
    }

    Build(intervals);
    size_ = intervals.size();
    root_ = &opt_nodes_[0];
  }

  // If input bag of intervals is empty, nothing to be done. Otherwise, we
  // build the tree.
  void Build(const std::vector<IntervalT>& intervals) {
    size_t n = intervals.size();
    IntervalT* sorted = newA(IntervalT, n);
    granular_for(i, 0, n, (n > kTuningGrainSize),
                 { sorted[i] = intervals[i]; });

    // Using std::sort.
    // std::sort(sorted.begin(), sorted.end(), SortByX);

    // Using pbbs's sampleSort.
    sampleSort(sorted, n, SortByX_());

    BuildHelper(sorted, 0, n);

    free(sorted);
  }

  // Joana: Nov 9th, 2021 -> here we want to flip X and Y, so that start time
  // is the "BST" ("key"), and duration is the "heap" ("priority").
  //
  // Recursive helper function that constructs the PST. Algorithm:
  // 1. If set of points P is empty, then return an empty leaf. Otherwise:
  //
  //  X = beginning of the interval => "priority"
  //  Y = end of the interval => "key"
  //
  //   p_min = point with smallest x-coordinate
  //   y_mid = median of y-coordinate of remaining points
  //   Pbelow = all points with y-coordinate less than y_mid
  //   Pabove = all points with y-coordinate greater than y_mid
  //
  // Root node of PST is a point v with p(v) = p_min and y(v) = y_mid.
  //
  // Assumes no intervals share the same X or Y coordinate.
  // TODO(jmf): Simulate this by using composite numbers.
  void BuildHelper(IntervalT* sorted_by_x, IntType start, IntType end) {
    //    CHECK(start <= end) << "Cannot build PST with invalid bounds";

    // end is always the end index + 1, therefore end - start is
    // always >= 1
    IntType size = end - start;
    IntType cur_nd_idx = start;
    auto& node = opt_nodes_[cur_nd_idx];
    node.subtree_sz_ = size;

    if (size == 0) {
      // Nothing to do here.
      return;
    }

    // Each node stores up to kPSTNumElementsPerLeaf.
    if (size <= kPSTNumElementsPerLeaf) {
      // Allocate chunk using DRAM or PMEM as appropriate.
      if (pmem_alloc_.has_value()) {
        node.value_ = pmem_alloc_->Allocate<IntervalT>(size);
      } else {
        node.value_ = newA(IntervalT, size);
      }

      // And now store the intervals.
      for (size_t i = 0; i < size; ++i) {
        node.value_[i] = sorted_by_x[cur_nd_idx + i];
      }

      // Even though each leaf stores multiple values, it still only has one Y
      // mid-point, and only two neighboring nodes.
      node.y_mid_ = sorted_by_x[cur_nd_idx].Y();
      node.left_ = nullptr;
      node.right_ = nullptr;
      return;
    }

    // Get interval with smallest X, and "remove" it from array. Internal nodes
    // only store a single interval value.
    //
    // NOTE: should we consider storing multiple values like we do in the
    // leaves?
    IntervalT p_min(sorted_by_x[cur_nd_idx]);

    // Feb 2022: Found jemalloc deallocate issue for large datasets (over 150M
    // vertices). Suspect same cause for thread-safe hist#Add parallel calls
    // (see TemporalGraph.h).
    //
    // Possibly related:
    // https://github.com/jemalloc/jemalloc/issues/1860
    // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
    node.value_ = new IntervalT();
    *(node.value_) = p_min;
    start++;

    // We need a copy of "sorted_by_x" because std::nth_element does not
    // preserve sorting.
    size_t n = end - start;
    IntervalT* x_copy = newA(IntervalT, n);

    if (n > kTuningGrainSize) {
      cilk_for(size_t i = 0; i < n; i++) { x_copy[i] = sorted_by_x[start + i]; }
    } else {
      // Huh, memcpy is slower? Expected it to be faster:
      // memcpy(x_copy, sorted_by_x + start, sizeof(IntervalT) * n);
      // Serial copy:
      //       for (size_t i = 0; i < n; i++) {
      //         x_copy[i] = sorted_by_x[start + i];

      std::copy_n(&sorted_by_x[start], n, x_copy);
    }

    size_t mid_idx = n / 2;
    /*
    if (n % 2 == 0 && n > 0) {
      mid_idx--;
    }
    */

    // std::nth_element implements quick_select + median of medians.
    std::nth_element(x_copy, x_copy + mid_idx, x_copy + n, cmp);
    // XXX: parallel version of nth_element ends up being slower for less than
    // 65K elements, and adding an if to check for size slows everything else.
    //
    // __gnu_parallel::nth_element(x_copy, x_copy + mid_idx, x_copy + n, cmp);

    // Now that we have the mid-point...
    const IntervalT& mid = x_copy[mid_idx];

    // Partition by below & above median (left and right), preserving relative
    // order.
    const auto it = std::stable_partition(
        sorted_by_x + start, sorted_by_x + end,
        [&mid](const IntervalT& i) { return i.Y() < mid.Y(); });

    // Recurse.
    IntType left_lower = start;
    IntType left_upper = (it - sorted_by_x);
    IntType right_lower = left_upper;
    IntType right_upper = end;
    node.y_mid_ = mid.Y();
    node.left_ = nullptr;
    node.right_ = nullptr;

    // Now that we're done accessing mid, we can free x_copy.
    free(x_copy);

    if (size >= kTuningGrainSize) {
      cilk_spawn BuildHelper_RecurseHelper(sorted_by_x, &(node.left_),
                                           left_lower, left_upper);
      BuildHelper_RecurseHelper(sorted_by_x, &(node.right_), right_lower,
                                right_upper);
      cilk_sync;
    } else {
      BuildHelper_RecurseHelper(sorted_by_x, &(node.left_), left_lower,
                                left_upper);
      BuildHelper_RecurseHelper(sorted_by_x, &(node.right_), right_lower,
                                right_upper);
    }
  }

  void BuildHelper_RecurseHelper(IntervalT* sorted_by_x,
                                 PSTNode<IntervalT>** node, IntType lower,
                                 IntType upper) {
    if (lower >= upper) {
      return;
    }
    BuildHelper(sorted_by_x, lower, upper);
    *node = &opt_nodes_[lower];
  }

  // Input: The root of a subtree and a query value x.
  // Output: All points in the subtree with x-coordinate at most x.
  //
  // Reports in O(1 + k_v) time all points in the subtree rooted at root whose
  // x-coordinate is at most x, where k_v is the number of reported points.
  void ReportInSubtree(PSTNode<IntervalT>* root,
                       std::vector<IntervalT>& results, IntType x) const {
    // Base case.
    if (root == nullptr) {
      return;
    }

    // Differentiate between internal and leaf nodes.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (intervals[i].X() <= x) {
          results.push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (interval.X() <= x) {
        results.push_back(interval);
      }
    }
    if (results.size() > 0) {
      ReportInSubtree(root->left_, results, x);
      ReportInSubtree(root->right_, results, x);
    }
  }

  // Input: Range, unbounded to the left (-INF,max_x] x [min_y, max_y]
  // Output: All points lying in the range.
  void QueryHelper(PSTNode<IntervalT>* root, std::vector<IntervalT>& results,
                   IntType max_x, IntType min_y, IntType max_y) const {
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
    if (first_interval.X() > max_x) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (min_y <= intervals[i].Y() && intervals[i].Y() <= max_y) {
          results.push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (min_y <= interval.Y() && interval.Y() <= max_y) {
        results.push_back(interval);
      }
    }

    if (min_y < root->y_mid_) {
      QueryHelper(root->left_, results, max_x, min_y, max_y);
    }

    if (root->y_mid_ <= max_y) {
      QueryHelper(root->right_, results, max_x, min_y, max_y);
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

  // Helper for parallel query implementation: count the number of results so
  // that we can preallocate parallel hash map of that size.
  //
  // Input: Range, unbounded to the left (-INF,max_x] x [min_y, max_y]
  // Output: Number of points lying in the range.
  size_t CountResultsParallelHelper(PSTNode<IntervalT>* root, IntType max_x,
                                    IntType min_y, IntType max_y) const {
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
    if (first_interval.X() > max_x) {
      return 0;
    }

    // Count the intervals stored under the currently visited node.
    size_t nodes_count = 0;

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (min_y <= intervals[i].Y() && intervals[i].Y() <= max_y) {
          nodes_count++;
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (min_y <= interval.Y() && interval.Y() <= max_y) {
        nodes_count++;
      }
    }

    // TODO: This section below is ignoring the grain size, need to update it.
    size_t left_count = 0;
    if (min_y < root->y_mid_) {
      left_count = cilk_spawn CountResultsParallelHelper(root->left_, max_x,
                                                         min_y, max_y);
    }
    size_t right_count = 0;
    if (root->y_mid_ <= max_y) {
      right_count =
          CountResultsParallelHelper(root->right_, max_x, min_y, max_y);
    }
    cilk_sync;

    return nodes_count + left_count + right_count;
  }

  // Helper for parallel query implementation: count the number of results so
  // that we can preallocate parallel hash map of that size.
  //
  // Input: Range, unbounded to the left (-INF,max_x] x [min_y, max_y]
  // Output: Number of points lying in the range.
  void CountResultsParallelHelper(PSTNode<IntervalT>* root,
                                  size_t* worker_results, IntType max_x,
                                  IntType min_y, IntType max_y) const {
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
    if (first_interval.X() > max_x) {
      return;
    }

    // Count the intervals stored under the currently visited node.
    size_t nodes_count = 0;

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (min_y <= intervals[i].Y() && intervals[i].Y() <= max_y) {
          worker_results[__cilkrts_get_worker_number()] += 1;
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (min_y <= interval.Y() && interval.Y() <= max_y) {
        worker_results[__cilkrts_get_worker_number()] += 1;
      }
    }

    // TODO: This section below is ignoring the grain size, need to update it.
    // left subtree
    if (min_y < root->y_mid_) {
      cilk_spawn CountResultsParallelHelper(root->left_, worker_results, max_x,
                                            min_y, max_y);
    }
    // right subtree
    if (root->y_mid_ <= max_y) {
      CountResultsParallelHelper(root->right_, worker_results, max_x, min_y,
                                 max_y);
    }
    cilk_sync;
  }

  // Input: Range, unbounded to the left (-INF,max_x] x [min_y, max_y]
  // Output: All points lying in the range.
  void QueryParallelHelper(PSTNode<IntervalT>* root,
                           Table<HashInterval, size_t>* results_table,
                           IntType max_x, IntType min_y, IntType max_y) const {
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
    if (first_interval.X() > max_x) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (min_y <= intervals[i].Y() && intervals[i].Y() <= max_y) {
          results_table->insert(&intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (min_y <= interval.Y() && interval.Y() <= max_y) {
        results_table->insert(root->value_);
      }
    }

    // Searches on left subtree spawn new parallel tasks.
    if ((min_y <= root->y_mid_) && (root->y_mid_ <= max_y)) {
      if ((root->subtree_sz_ > kTuningGrainSize)) {
        cilk_spawn QueryParallelHelper(root->left_, results_table, max_x, min_y,
                                       max_y);
      } else {
        QueryParallelHelper(root->left_, results_table, max_x, min_y, max_y);
      }
      QueryParallelHelper(root->right_, results_table, max_x, min_y, max_y);
      cilk_sync;
    } else if (min_y < root->y_mid_) {
      QueryParallelHelper(root->left_, results_table, max_x, min_y, max_y);
    } else if (root->y_mid_ <= max_y) {
      QueryParallelHelper(root->right_, results_table, max_x, min_y, max_y);
    }
  }

  // Input: Range, unbounded to the left (-INF,max_x] x [min_y, max_y]
  // Output: All points lying in the range.
  // XXX: COPY PASTA FROM PARALLEL HELPER
  void QueryParallelLocalArraysHelper(PSTNode<IntervalT>* root,
                                      std::vector<IntervalT>** results_table,
                                      IntType max_x, IntType min_y,
                                      IntType max_y) const {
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
    if (first_interval.X() > max_x) {
      return;
    }

    // Include all intervals contained in this node, if appropriate.
    if (is_leaf) {
      IntervalT* intervals = root->value_;
      for (size_t i = 0; i < root->subtree_sz_; ++i) {
        if (min_y <= intervals[i].Y() && intervals[i].Y() <= max_y) {
          results_table[__cilkrts_get_worker_number()]->push_back(intervals[i]);
        }
      }
    } else {
      const IntervalT& interval = *(root->value_);
      if (min_y <= interval.Y() && interval.Y() <= max_y) {
        results_table[__cilkrts_get_worker_number()]->push_back(interval);
      }
    }
    /*
        // Searches on left subtree spawn new parallel tasks.
        if (min_y < root->y_mid_) {
          if (root->subtree_sz_ > kTuningGrainSize) {
            cilk_spawn QueryParallelLocalArraysHelper(root->left_,
       results_table, max_x, min_y, max_y); } else {
            QueryParallelLocalArraysHelper(root->left_, results_table, max_x,
       min_y, max_y);
          }
        }

        if (root->y_mid_ <= max_y) {
          QueryParallelLocalArraysHelper(root->right_, results_table, max_x,
       min_y, max_y);
        }
        cilk_sync;
    */

    if ((min_y <= root->y_mid_) && (root->y_mid_ <= max_y)) {
      if ((root->subtree_sz_ > kTuningGrainSize)) {
        cilk_spawn QueryParallelLocalArraysHelper(root->left_, results_table,
                                                  max_x, min_y, max_y);
      } else {
        QueryParallelLocalArraysHelper(root->left_, results_table, max_x, min_y,
                                       max_y);
      }
      QueryParallelLocalArraysHelper(root->right_, results_table, max_x, min_y,
                                     max_y);
      cilk_sync;
    } else if (min_y < root->y_mid_) {
      QueryParallelLocalArraysHelper(root->left_, results_table, max_x, min_y,
                                     max_y);
    } else if (root->y_mid_ <= max_y) {
      QueryParallelLocalArraysHelper(root->right_, results_table, max_x, min_y,
                                     max_y);
    }
  }

  // Print PST using in-order traversal.
  void PrintInOrder(std::ostream& os, PSTNode<IntervalT>* root,
                    size_t level) const {
    if (root == nullptr) {
      return;
    }

    PrintInOrder(os, root->left_, level + 1);
    for (size_t i = 0; i < level; i++) {
      os << "**";
    }
    os << " " << *root << std::endl;
    PrintInOrder(os, root->right_, level + 1);
  }

  // Used by std::sort.
  static bool SortByX(const IntervalT& lhs, const IntervalT& rhs) {
    return lhs.X() < rhs.X();
  }

  // Used by pbbs::sampleSort.
  struct SortByX_ {
    bool operator()(const IntervalT& lhs, const IntervalT& rhs) {
      return lhs.X() < rhs.X();
    }
  };

 public:
  // Represents the type of object stored by this PST. Should be used by outer
  // containers of PSTs that need to specify custom allocators for its
  // internal nodes. E.g.,:
  //
  // using P = PST<IntervalT>
  // std::map<key_t, P, std::allocator<P::value_type>>
  //
  // See more usage examples in TemporalGraph
  typedef PSTNode<IntervalT> value_type;

  // Builds the PST from input intervals.
  explicit PST(const std::vector<IntervalT>& intervals,
               const std::optional<PMEMAlloc>& pmem_alloc = std::nullopt)
      : opt_nodes_(nullptr), root_(nullptr), size_(0), pmem_alloc_(pmem_alloc) {
    Init(intervals);
  }

  /*
  // FIXME: jemalloc segfaults on PMEMAlloc::Free.
  //
  // Related:
  // https://github.com/memkind/memkind/issues/63
  // https://github.com/memkind/memkind/issues/683
  ~PST() {
    if (opt_nodes_ != nullptr) {
      if (pmem_alloc_.has_value()) {
        pmem_alloc_->Free<PSTNode<IntervalT>>(opt_nodes_);
      } else {
        free(opt_nodes_);
      }
    }
  }
  */

  size_t Size() const { return size_; }

  void Draw() { DrawHelper(root_, 0, 'S'); }

  // draw helper: in-order traversal
  void DrawHelper(PSTNode<IntervalT>* root, size_t level, char side) {
    if (root == nullptr) {
      return;
    }

    DrawHelper(root->left_, level + 1, 'L');

    for (size_t i = 0; i < level; i++) {
      std::cerr << "--";
    }
    std::cerr << " (" << side << ")";

    // Drawing strategy depends on whether this is an internal or leaf node.
    bool is_leaf = (root->left_ == nullptr && root->right_ == nullptr);
    if (is_leaf) {
      std::cerr << " leaf: [ ";
      for (size_t i = 0; i < root->subtree_sz_; i++) {
        std::cerr << root->value_[i] << " ";
      }
      std::cerr << "]\n";
    } else {
      std::cerr << " node: (";
      std::cerr << *(root->value_);
      std::cerr << "), y_mid_: " << root->y_mid_ << "\n";
    }

    DrawHelper(root->right_, level + 1, 'R');
  }

  // TODO: make it private; just public now for testing.
  std::vector<IntervalT> ReportInTree(IntType x) {
    std::vector<IntervalT> intervals;
    ReportInSubtree(root_, intervals, x);

    return intervals;
  }

  // NOTE:
  //   X = beginning of interval => "priority"
  //   Y = end of interval => "key"
  std::vector<IntervalT> Query(IntType max_x, IntType min_y, IntType max_y) {
    //    serial_query_vec_init_t.start();
    std::vector<IntervalT> intervals;
    intervals.reserve(size_);  // FIXME: why? should be CountResults()
    //    serial_query_vec_init_t.stop();

    //    serial_query_t.start();
    QueryHelper(root_, intervals, max_x, min_y, max_y);
    //    serial_query_t.stop();

    //    serial_query_vec_init_t.reportTotal("init vec of intervals");
    //    serial_query_t.reportTotal("query");

    return intervals;
  }

  // NOTE:
  //   X = beginning of interval => "priority"
  //   Y = end of interval => "key"
  std::vector<IntervalT> QueryParallel(IntType max_x, IntType min_y,
                                       IntType max_y) {
    // Allocate a parallel hash table for the number of matches.
    //    count_t.start();
    size_t num_results = CountResults(max_x, min_y, max_y);
    //    count_t.stop();

    //    partable_alloc_t.start();
    using ParTable = Table<HashInterval, size_t>;
    ParTable* results_table = new ParTable(num_results, HashInterval(), 1);
    //    partable_alloc_t.stop();

    //    query_t.start();
    QueryParallelHelper(root_, results_table, max_x, min_y, max_y);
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

  // NOTE:
  //   X = beginning of interval => "priority"
  //   Y = end of interval => "key"
  std::vector<IntervalT> QueryParallelLocalArrays(IntType max_x, IntType min_y,
                                                  IntType max_y) {
    /*
        // XXX: use serial version if our tree is super tiny.
        if (size_ <= kTuningGrainSize * __cilkrts_get_nworkers()) {
          return Query(max_x, min_y, max_y);
        }
    */
    /*
    // XXX: use serial version if the number of results is small.
    size_t n_results = CountResults(max_x, min_y, max_y);
    if (n_results < kTuningGrainSize * __cilkrts_get_nworkers()) {
      return Query(max_x, min_y, max_y);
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
    QueryParallelLocalArraysHelper(root_, results_table, max_x, min_y, max_y);
#ifdef PERF_DEBUG
    par_query_t.stop();
#endif
    // Merge results and return single vector: version with std::move.
    /*
        size_t num_results = CountResults(max_x, min_y, max_y);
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
    size_t* offsets = newA(size_t, num_partitions);

    // For better load balancing amongst the number of specified workers.
    for (size_t i = 0; i < num_partitions; i++) {
      offsets[i] = results_table[i]->size();
    }
#ifdef PERF_DEBUG
    par_merge_init_t.stop();

    par_merge_psum_t.start();
#endif
    // Build prefix sums.
    size_t num_results = pbbs::sequence::plusReduce(offsets, num_partitions);
    pbbs::sequence::plusScan(offsets, offsets, num_partitions);
    std::vector<IntervalT> results(num_results);  // XXX: expensive init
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
    // FIXME: delete.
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

  // Used by clients when deciding whether to use additional level of
  // parallelism.
  size_t CountResults(IntType max_x, IntType min_y, IntType max_y) {
    return CountResultsParallelHelper(root_, max_x, min_y, max_y);
  }

  // Used by clients when deciding whether to use additional level of
  // parallelism.
  //
  // Implementation using an array for local workers to update, and then prefix
  // sum.
  size_t CountResultsWithArray(IntType max_x, IntType min_y, IntType max_y) {
    size_t n_workers = __cilkrts_get_nworkers();
    size_t* worker_results = newA(size_t, n_workers);
    for (size_t i = 0; i < n_workers; ++i) {
      worker_results[i] = 0;
    }

    CountResultsParallelHelper(root_, worker_results, max_x, min_y, max_y);
    size_t n_results = pbbs::sequence::plusReduce(worker_results, n_workers);

    return n_results;
  }

  friend std::ostream& operator<<(std::ostream& os, const PST& tree) {
    tree.PrintInOrder(os, tree.root_, 0);
    return os;
  }
};  // namespace core

}  // namespace core

#endif  // CORE_PST_H_
