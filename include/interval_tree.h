#ifndef INTERVAL_TREE_H_
#define INTERVAL_TREE_H_

#include <algorithm>
#include <memory>

#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

// The interval tree data structure
//
// Stores a set of closed intervals [st, ed] (inclusive). Supports:
//   - stabbing query at time t: st <= t <= ed
//   - interval query [qs, qe] (overlap): st <= qe && qs <= ed
//
// Requirements on Edge:
//   - Edge has fields: uintT st; uintT ed;
//
// Implementation notes:
//   Each node stores the intervals that cross its center (st <= center <= ed).
//   Those "crossing" intervals are stored in two orders:
//     - cross_by_start: sorted by st ascending
//     - cross_by_end:   sorted by ed descending
//   This gives O(log n + k) behavior for typical workloads.

template <typename Edge>
class CenteredIntervalTree {
 private:
  struct Node {
    uintT center;
    parlay::sequence<Edge> cross_by_start;
    parlay::sequence<Edge> cross_by_end;
    std::unique_ptr<Node> left;
    std::unique_ptr<Node> right;
  };

  std::unique_ptr<Node> root_;
  size_t size_ = 0;

  static uintT ChooseCenter(const parlay::sequence<Edge>& intervals) {
    // Median of all endpoints.
    parlay::sequence<uintT> endpoints(2 * intervals.size());
    parlay::parallel_for(0, intervals.size(), [&](size_t i) {
      endpoints[2 * i] = intervals[i].st;
      endpoints[2 * i + 1] = intervals[i].ed;
    });
    parlay::sort_inplace(endpoints);
    return endpoints[endpoints.size() / 2];
  }

  static std::unique_ptr<Node> BuildNode(parlay::sequence<Edge> intervals) {
    if (intervals.empty()) return nullptr;

    auto node = std::make_unique<Node>();
    node->center = ChooseCenter(intervals);

    parlay::sequence<Edge> left_seq;
    parlay::sequence<Edge> right_seq;
    parlay::sequence<Edge> cross_seq;
    left_seq.reserve(intervals.size());
    right_seq.reserve(intervals.size());
    cross_seq.reserve(intervals.size());

    for (const auto& e : intervals) {
      if (e.ed < node->center) {
        left_seq.push_back(e);
      } else if (e.st > node->center) {
        right_seq.push_back(e);
      } else {
        cross_seq.push_back(e);
      }
    }

    node->cross_by_start = cross_seq;
    parlay::sort_inplace(
        node->cross_by_start,
        [](const Edge& a, const Edge& b) { return a.st < b.st; });

    node->cross_by_end = cross_seq;
    parlay::sort_inplace(node->cross_by_end, [](const Edge& a, const Edge& b) {
      return a.ed > b.ed;
    });

    node->left = BuildNode(std::move(left_seq));
    node->right = BuildNode(std::move(right_seq));
    return node;
  }

  template <typename Predicate, typename Visitor>
  static void ForEachNode(const Node* node, Predicate f, Visitor g) {
    if (!node) return;
    ForEachNode(node->left.get(), f, g);
    for (const auto& e : node->cross_by_start) {
      if (f(e)) g(e);
    }
    ForEachNode(node->right.get(), f, g);
  }

  template <typename Predicate, typename Visitor>
  static void StabNode(const Node* node, uintT t, Predicate f, Visitor g) {
    if (!node) return;

    if (t < node->center) {
      // crossing contains t iff st <= t
      for (const auto& e : node->cross_by_start) {
        if (e.st > t) break;
        if (f(e)) g(e);
      }
      StabNode(node->left.get(), t, f, g);
    } else if (t > node->center) {
      // crossing contains t iff ed >= t
      for (const auto& e : node->cross_by_end) {
        if (e.ed < t) break;
        if (f(e)) g(e);
      }
      StabNode(node->right.get(), t, f, g);
    } else {
      for (const auto& e : node->cross_by_start) {
        if (f(e)) g(e);
      }
    }
  }

  template <typename Predicate, typename Visitor>
  static void OverlapNode(const Node* node, uintT qs, uintT qe, Predicate f,
                          Visitor g) {
    if (!node) return;
    if (qs > qe) return;

    if (qe < node->center) {
      // overlap with crossing iff st <= qe
      for (const auto& e : node->cross_by_start) {
        if (e.st > qe) break;
        if (f(e)) g(e);
      }
      OverlapNode(node->left.get(), qs, qe, f, g);
    } else if (qs > node->center) {
      // overlap with crossing iff ed >= qs
      for (const auto& e : node->cross_by_end) {
        if (e.ed < qs) break;
        if (f(e)) g(e);
      }
      OverlapNode(node->right.get(), qs, qe, f, g);
    } else {
      // query spans center: all crossing overlap
      for (const auto& e : node->cross_by_start) {
        if (f(e)) g(e);
      }
      OverlapNode(node->left.get(), qs, qe, f, g);
      OverlapNode(node->right.get(), qs, qe, f, g);
    }
  }

 public:
  CenteredIntervalTree() = default;
  explicit CenteredIntervalTree(const parlay::sequence<Edge>& intervals) {
    Build(intervals);
  }

  size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }

  void Build(const parlay::sequence<Edge>& intervals) {
    size_ = intervals.size();
    root_ = BuildNode(intervals);
  }

  template <typename Predicate, typename Visitor>
  void ForEach(Predicate f, Visitor g) const {
    ForEachNode(root_.get(), f, g);
  }

  template <typename Predicate, typename Visitor>
  void Stab(uintT t, Predicate f, Visitor g) const {
    StabNode(root_.get(), t, f, g);
  }

  template <typename Predicate, typename Visitor>
  void Overlap(uintT qs, uintT qe, Predicate f, Visitor g) const {
    OverlapNode(root_.get(), qs, qe, f, g);
  }

  template <typename Predicate>
  parlay::sequence<Edge> Stab(uintT t, Predicate f) const {
    parlay::sequence<Edge> out;
    Stab(t, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> Stab(uintT t) const {
    return Stab(t, [](const Edge&) { return true; });
  }

  template <typename Predicate>
  parlay::sequence<Edge> Overlap(uintT qs, uintT qe, Predicate f) const {
    parlay::sequence<Edge> out;
    Overlap(qs, qe, f, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  parlay::sequence<Edge> Overlap(uintT qs, uintT qe) const {
    return Overlap(qs, qe, [](const Edge&) { return true; });
  }
};

#endif  // INTERVAL_TREE_H_
