#ifndef INTERVAL_TREE_H_
#define INTERVAL_TREE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

// Interval tree over closed intervals [st, ed] (inclusive).
//
// Supports:
//   - stabbing query at time t: st <= t <= ed
//   - overlap query [qs, qe]: st <= qe && qs <= ed

template <typename Edge>
class CenteredIntervalTree {
 private:
  static constexpr size_t kDefaultLeafCutoff = 256;

  struct Node {
    bool leaf = false;
    uintT center = 0;

    int32_t left = -1;
    int32_t right = -1;

    // cross edges arenas
    size_t start_off = 0, start_len = 0;  // sorted by st asc
    size_t end_off = 0, end_len = 0;      // sorted by ed desc

    // leaf arena
    size_t leaf_off = 0, leaf_len = 0;
  };

  // Flattened storage
  parlay::sequence<Node> nodes_;
  parlay::sequence<Edge> start_edges_;
  parlay::sequence<Edge> end_edges_;
  parlay::sequence<Edge> leaf_edges_;

  int32_t root_ = -1;
  size_t size_ = 0;
  size_t leaf_cutoff_ = kDefaultLeafCutoff;

  static inline bool Contains(const Edge& e, uintT t) {
    return e.st <= t && t <= e.ed;
  }
  static inline bool Overlaps(const Edge& e, uintT qs, uintT qe) {
    return e.st <= qe && qs <= e.ed;
  }

  static uintT ChooseCenter(const parlay::sequence<Edge>& intervals) {
    // Median of all endpoints using nth_element (O(n)).
    const size_t n = intervals.size();
    parlay::sequence<uintT> endpoints(2 * n);
    parlay::parallel_for(0, n, [&](size_t i) {
      endpoints[2 * i] = intervals[i].st;
      endpoints[2 * i + 1] = intervals[i].ed;
    });
    auto* begin = endpoints.data();
    auto* mid = begin + endpoints.size() / 2;
    auto* end = begin + endpoints.size();
    std::nth_element(begin, mid, end);
    return *mid;
  }

  // Append a list into an arena, return (off,len).
  static inline std::pair<size_t, size_t> AppendArena(
      parlay::sequence<Edge>& arena, const parlay::sequence<Edge>& xs) {
    const size_t off = arena.size();
    arena.append(xs);
    return {off, xs.size()};
  }

  // Build returns node index in nodes_ (or -1).
  int32_t BuildNodeFlat(parlay::sequence<Edge> intervals) {
    if (intervals.empty()) return -1;

    // Leaf: store as-is (no need to sort).
    if (intervals.size() <= leaf_cutoff_) {
      Node node;
      node.leaf = true;
      node.leaf_off = leaf_edges_.size();
      node.leaf_len = intervals.size();
      leaf_edges_.append(intervals);
      nodes_.push_back(std::move(node));
      return static_cast<int32_t>(nodes_.size() - 1);
    }

    Node node;
    node.leaf = false;
    node.center = ChooseCenter(intervals);

    parlay::sequence<Edge> left_seq;
    parlay::sequence<Edge> right_seq;
    parlay::sequence<Edge> cross_seq;

    left_seq.reserve(intervals.size() / 2);
    right_seq.reserve(intervals.size() / 2);
    cross_seq.reserve(intervals.size());

    for (const auto& e : intervals) {
      if (e.ed < node.center) {
        left_seq.push_back(e);
      } else if (e.st > node.center) {
        right_seq.push_back(e);
      } else {
        cross_seq.push_back(e);
      }
    }

    // cross_by_start (sorted by st asc)
    parlay::sequence<Edge> cross_by_start = cross_seq;
    parlay::sort_inplace(cross_by_start, [](const Edge& a, const Edge& b) {
      if (a.st != b.st) return a.st < b.st;
      // tie-breaker helps determinism, usually free
      return a.ed < b.ed;
    });

    // cross_by_end (sorted by ed desc)
    parlay::sequence<Edge> cross_by_end = std::move(cross_seq);
    parlay::sort_inplace(cross_by_end, [](const Edge& a, const Edge& b) {
      if (a.ed != b.ed) return a.ed > b.ed;
      return a.st > b.st;
    });

    // Append cross lists to flat arenas
    node.start_off = start_edges_.size();
    node.start_len = cross_by_start.size();
    start_edges_.append(cross_by_start);

    node.end_off = end_edges_.size();
    node.end_len = cross_by_end.size();
    end_edges_.append(cross_by_end);

    // Push node first to get index, then build children, then patch indices
    nodes_.push_back(std::move(node));
    const int32_t my = static_cast<int32_t>(nodes_.size() - 1);

    const int32_t l = BuildNodeFlat(std::move(left_seq));
    const int32_t r = BuildNodeFlat(std::move(right_seq));
    nodes_[my].left = l;
    nodes_[my].right = r;

    return my;
  }

  template <typename Predicate, typename Visitor>
  void ForEachNode(int32_t idx, Predicate f, Visitor g) const {
    if (idx < 0) return;
    const Node& node = nodes_[idx];

    if (node.leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;
      for (size_t i = 0; i < node.leaf_len; i++) {
        const Edge& e = base[i];
        if (f(e)) g(e);
      }
      return;
    }

    ForEachNode(node.left, f, g);

    const Edge* sb = start_edges_.data() + node.start_off;
    for (size_t i = 0; i < node.start_len; i++) {
      const Edge& e = sb[i];
      if (f(e)) g(e);
    }

    ForEachNode(node.right, f, g);
  }

  template <typename Predicate, typename Visitor>
  void StabNode(int32_t idx, uintT t, Predicate f, Visitor g) const {
    if (idx < 0) return;
    const Node& node = nodes_[idx];

    if (node.leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;
      for (size_t i = 0; i < node.leaf_len; i++) {
        const Edge& e = base[i];
        if (Contains(e, t) && f(e)) g(e);
      }
      return;
    }

    if (t < node.center) {
      // crossing contains t iff st <= t
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (e.st > t) break;
        if (f(e)) g(e);
      }
      StabNode(node.left, t, f, g);
    } else if (t > node.center) {
      // crossing contains t iff ed >= t
      const Edge* eb = end_edges_.data() + node.end_off;
      for (size_t i = 0; i < node.end_len; i++) {
        const Edge& e = eb[i];
        if (e.ed < t) break;
        if (f(e)) g(e);
      }
      StabNode(node.right, t, f, g);
    } else {
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (f(e)) g(e);
      }
    }
  }

  template <typename Predicate, typename Visitor>
  void OverlapNode(int32_t idx, uintT qs, uintT qe, Predicate f,
                   Visitor g) const {
    if (idx < 0) return;
    if (qs > qe) return;

    const Node& node = nodes_[idx];

    if (node.leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;
      for (size_t i = 0; i < node.leaf_len; i++) {
        const Edge& e = base[i];
        if (Overlaps(e, qs, qe) && f(e)) g(e);
      }
      return;
    }

    if (qe < node.center) {
      // overlap with crossing iff st <= qe
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (e.st > qe) break;
        if (f(e)) g(e);
      }
      OverlapNode(node.left, qs, qe, f, g);
    } else if (qs > node.center) {
      // overlap with crossing iff ed >= qs
      const Edge* eb = end_edges_.data() + node.end_off;
      for (size_t i = 0; i < node.end_len; i++) {
        const Edge& e = eb[i];
        if (e.ed < qs) break;
        if (f(e)) g(e);
      }
      OverlapNode(node.right, qs, qe, f, g);
    } else {
      // query spans center: all crossing overlap
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (f(e)) g(e);
      }
      OverlapNode(node.left, qs, qe, f, g);
      OverlapNode(node.right, qs, qe, f, g);
    }
  }

 public:
  CenteredIntervalTree() = default;

  explicit CenteredIntervalTree(const parlay::sequence<Edge>& intervals) {
    Build(intervals);
  }

  CenteredIntervalTree(const parlay::sequence<Edge>& intervals,
                       size_t leaf_cutoff) {
    leaf_cutoff_ = (leaf_cutoff == 0 ? 1 : leaf_cutoff);
    Build(intervals);
  }

  size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }

  void SetLeafCutoff(size_t leaf_cutoff) {
    leaf_cutoff_ = (leaf_cutoff == 0 ? 1 : leaf_cutoff);
  }
  size_t leaf_cutoff() const { return leaf_cutoff_; }

  void Build(const parlay::sequence<Edge>& intervals) {
    size_ = intervals.size();

    nodes_.clear();
    start_edges_.clear();
    end_edges_.clear();
    leaf_edges_.clear();

    // Rough reservations (not exact, but reduces realloc).
    nodes_.reserve(intervals.size() / std::max<size_t>(leaf_cutoff_, 1) + 8);
    start_edges_.reserve(intervals.size());
    end_edges_.reserve(intervals.size());
    leaf_edges_.reserve(intervals.size());

    // Build from a moved copy to avoid extra copies during recursion.
    parlay::sequence<Edge> tmp = intervals;
    root_ = BuildNodeFlat(std::move(tmp));
  }

  template <typename Predicate, typename Visitor>
  void ForEach(Predicate f, Visitor g) const {
    ForEachNode(root_, f, g);
  }

  template <typename Predicate, typename Visitor>
  void Stab(uintT t, Predicate f, Visitor g) const {
    StabNode(root_, t, f, g);
  }

  template <typename Predicate, typename Visitor>
  void Overlap(uintT qs, uintT qe, Predicate f, Visitor g) const {
    OverlapNode(root_, qs, qe, f, g);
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
