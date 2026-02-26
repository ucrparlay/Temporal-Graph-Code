#ifndef INTERVAL_TREE_H_
#define INTERVAL_TREE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

#include "predicate.h"
#include "temporal_edge.h"

#ifndef uintT
using uintT = uint32_t;
#endif

#ifndef uintV
using uintV = uint32_t;
#endif

// =====================================
// Centered Interval Tree (static index)
// =====================================
// Supports Edge time layouts:
//   (1) e.st / e.ed
//   (2) e.temporal_info.st / e.temporal_info.ed
//   (3) e.temporal_info.first / e.temporal_info.second
//
// Query APIs:
//   - Build(intervals)
//   - Stab(t, pred, visit)      : point stabbing (Cover)
//   - Overlap(qs, qe, pred, visit)

template <typename Edge>
class CenteredIntervalTree {
 private:
  static constexpr size_t kDefaultLeafCutoff = 256;

  // ----------------------------
  // Edge time access helpers
  // ----------------------------
  template <class T, class = void>
  struct has_st_ed : std::false_type {};
  template <class T>
  struct has_st_ed<T, std::void_t<decltype(std::declval<T>().st),
                                  decltype(std::declval<T>().ed)>>
      : std::true_type {};

  template <class T, class = void>
  struct has_temporal_info_st_ed : std::false_type {};
  template <class T>
  struct has_temporal_info_st_ed<
      T, std::void_t<decltype(std::declval<T>().temporal_info.st),
                     decltype(std::declval<T>().temporal_info.ed)>>
      : std::true_type {};

  template <class T, class = void>
  struct has_temporal_info_pair : std::false_type {};
  template <class T>
  struct has_temporal_info_pair<
      T, std::void_t<decltype(std::declval<T>().temporal_info.first),
                     decltype(std::declval<T>().temporal_info.second)>>
      : std::true_type {};

  static inline uintT EdgeSt(const Edge& e) {
    if constexpr (has_st_ed<Edge>::value) {
      return static_cast<uintT>(e.st);
    } else if constexpr (has_temporal_info_st_ed<Edge>::value) {
      return static_cast<uintT>(e.temporal_info.st);
    } else if constexpr (has_temporal_info_pair<Edge>::value) {
      return static_cast<uintT>(e.temporal_info.first);
    } else {
      static_assert(has_st_ed<Edge>::value || has_temporal_info_st_ed<Edge>::value ||
                        has_temporal_info_pair<Edge>::value,
                    "CenteredIntervalTree<Edge>: Edge must have (st,ed) or temporal_info.(st,ed) or temporal_info.(first,second)");
      return 0;
    }
  }

  static inline uintT EdgeEd(const Edge& e) {
    if constexpr (has_st_ed<Edge>::value) {
      return static_cast<uintT>(e.ed);
    } else if constexpr (has_temporal_info_st_ed<Edge>::value) {
      return static_cast<uintT>(e.temporal_info.ed);
    } else if constexpr (has_temporal_info_pair<Edge>::value) {
      return static_cast<uintT>(e.temporal_info.second);
    } else {
      static_assert(has_st_ed<Edge>::value || has_temporal_info_st_ed<Edge>::value ||
                        has_temporal_info_pair<Edge>::value,
                    "CenteredIntervalTree<Edge>: Edge must have (st,ed) or temporal_info.(st,ed) or temporal_info.(first,second)");
      return 0;
    }
  }

  static inline bool Contains(const Edge& e, uintT t) {
    return EdgeSt(e) <= t && t <= EdgeEd(e);
  }
  static inline bool Overlaps(const Edge& e, uintT qs, uintT qe) {
    return EdgeSt(e) <= qe && qs <= EdgeEd(e);
  }

  struct Node {
    bool is_leaf = false;
    uintT center = 0;

    // cross edges stored in two blocks:
    //  - start_edges_ block sorted by start asc
    //  - end_edges_   block sorted by end desc
    size_t start_off = 0, start_len = 0;
    size_t end_off = 0, end_len = 0;

    // Leaf block in leaf_edges_
    size_t leaf_off = 0, leaf_len = 0;

    int left = -1;
    int right = -1;
  };

  parlay::sequence<Node> nodes_;
  parlay::sequence<Edge> start_edges_;
  parlay::sequence<Edge> end_edges_;
  parlay::sequence<Edge> leaf_edges_;
  size_t leaf_cutoff_ = kDefaultLeafCutoff;

  static uintT ChooseCenter(const parlay::sequence<Edge>& intervals) {
    const size_t n = intervals.size();
    parlay::sequence<uintT> endpoints(2 * n);
    parlay::parallel_for(0, n, [&](size_t i) {
      endpoints[2 * i] = EdgeSt(intervals[i]);
      endpoints[2 * i + 1] = EdgeEd(intervals[i]);
    });
    auto* begin = endpoints.data();
    auto* mid = begin + endpoints.size() / 2;
    std::nth_element(begin, mid, begin + endpoints.size());
    return *mid;
  }

  int BuildRec(const parlay::sequence<Edge>& intervals) {
    const int id = static_cast<int>(nodes_.size());
    nodes_.push_back(Node{});
    Node& node = nodes_.back();

    if (intervals.size() <= leaf_cutoff_) {
      node.is_leaf = true;
      node.leaf_off = leaf_edges_.size();
      node.leaf_len = intervals.size();
      leaf_edges_.append(intervals);
      return id;
    }

    node.center = ChooseCenter(intervals);

    parlay::sequence<Edge> left_seq, right_seq, cross_seq;
    left_seq.reserve(intervals.size() / 2);
    right_seq.reserve(intervals.size() / 2);
    cross_seq.reserve(intervals.size());

    for (const auto& e : intervals) {
      if (EdgeEd(e) < node.center) {
        left_seq.push_back(e);
      } else if (EdgeSt(e) > node.center) {
        right_seq.push_back(e);
      } else {
        cross_seq.push_back(e);
      }
    }

    // cross_by_start (st asc)
    node.start_off = start_edges_.size();
    node.start_len = cross_seq.size();
    {
      parlay::sequence<Edge> cross_by_start = cross_seq;
      parlay::sort_inplace(cross_by_start, [](const Edge& a, const Edge& b) {
        const uintT as = EdgeSt(a), bs = EdgeSt(b);
        if (as != bs) return as < bs;
        const uintT ae = EdgeEd(a), be = EdgeEd(b);
        return ae < be;
      });
      start_edges_.append(cross_by_start);
    }

    // cross_by_end (ed desc)
    node.end_off = end_edges_.size();
    node.end_len = cross_seq.size();
    {
      parlay::sequence<Edge> cross_by_end = std::move(cross_seq);
      parlay::sort_inplace(cross_by_end, [](const Edge& a, const Edge& b) {
        const uintT ae = EdgeEd(a), be = EdgeEd(b);
        if (ae != be) return ae > be;
        const uintT as = EdgeSt(a), bs = EdgeSt(b);
        return as > bs;
      });
      end_edges_.append(cross_by_end);
    }

    node.left = left_seq.empty() ? -1 : BuildRec(left_seq);
    node.right = right_seq.empty() ? -1 : BuildRec(right_seq);
    return id;
  }

  template <typename PredFn, typename VisitFn>
  void StabNode(int id, uintT t, PredFn&& pred, VisitFn&& visit) const {
    if (id < 0) return;
    const Node& node = nodes_[id];

    if (node.is_leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;
      for (size_t i = 0; i < node.leaf_len; i++) {
        const Edge& e = base[i];
        if (Contains(e, t) && pred(e)) visit(e);
      }
      return;
    }

    if (t < node.center) {
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (EdgeSt(e) > t) break;
        if (Contains(e, t) && pred(e)) visit(e);
      }
      StabNode(node.left, t, pred, visit);
    } else if (t > node.center) {
      const Edge* eb = end_edges_.data() + node.end_off;
      for (size_t i = 0; i < node.end_len; i++) {
        const Edge& e = eb[i];
        if (EdgeEd(e) < t) break;
        if (Contains(e, t) && pred(e)) visit(e);
      }
      StabNode(node.right, t, pred, visit);
    } else {
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (pred(e)) visit(e);
      }
    }
  }

  template <typename PredFn, typename VisitFn>
  void OverlapNode(int id, uintT qs, uintT qe, PredFn&& pred, VisitFn&& visit) const {
    if (id < 0) return;
    const Node& node = nodes_[id];

    if (node.is_leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;
      for (size_t i = 0; i < node.leaf_len; i++) {
        const Edge& e = base[i];
        if (Overlaps(e, qs, qe) && pred(e)) visit(e);
      }
      return;
    }

    if (qe < node.center) {
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (EdgeSt(e) > qe) break;
        if (Overlaps(e, qs, qe) && pred(e)) visit(e);
      }
      OverlapNode(node.left, qs, qe, pred, visit);
    } else if (qs > node.center) {
      const Edge* eb = end_edges_.data() + node.end_off;
      for (size_t i = 0; i < node.end_len; i++) {
        const Edge& e = eb[i];
        if (EdgeEd(e) < qs) break;
        if (Overlaps(e, qs, qe) && pred(e)) visit(e);
      }
      OverlapNode(node.right, qs, qe, pred, visit);
    } else {
      const Edge* sb = start_edges_.data() + node.start_off;
      for (size_t i = 0; i < node.start_len; i++) {
        const Edge& e = sb[i];
        if (Overlaps(e, qs, qe) && pred(e)) visit(e);
      }
      OverlapNode(node.left, qs, qe, pred, visit);
      OverlapNode(node.right, qs, qe, pred, visit);
    }
  }

 public:
  CenteredIntervalTree() = default;
  explicit CenteredIntervalTree(size_t leaf_cutoff) : leaf_cutoff_(leaf_cutoff) {}

  void Clear() {
    nodes_.clear();
    start_edges_.clear();
    end_edges_.clear();
    leaf_edges_.clear();
  }

  void Build(const parlay::sequence<Edge>& intervals) {
    Clear();
    if (intervals.empty()) {
      nodes_.push_back(Node{});
      nodes_[0].is_leaf = true;
      nodes_[0].leaf_off = 0;
      nodes_[0].leaf_len = 0;
      return;
    }
    BuildRec(intervals);
  }

  bool Empty() const { return nodes_.empty(); }

  template <typename PredFn, typename VisitFn>
  void Stab(uintT t, PredFn&& pred, VisitFn&& visit) const {
    if (nodes_.empty()) return;
    StabNode(0, t, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }

  template <typename PredFn, typename VisitFn>
  void Overlap(uintT qs, uintT qe, PredFn&& pred, VisitFn&& visit) const {
    if (nodes_.empty()) return;
    if (qs > qe) std::swap(qs, qe);
    OverlapNode(0, qs, qe, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }

  template <typename PredFn, typename VisitFn>
  void ForEachStab(uintT t, PredFn&& pred, VisitFn&& visit) const {
    Stab(t, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }

  template <typename PredFn, typename VisitFn>
  void ForEachOverlap(uintT qs, uintT qe, PredFn&& pred, VisitFn&& visit) const {
    Overlap(qs, qe, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }
};

// ======================================================
// IntervalTreeContainer
// ======================================================

template <typename Weight>
class IntervalTreeContainer {
 public:
  using TemporalInfo = TimeInterval;
  using Edge = TemporalEdge<Weight, TemporalInfo>;
  using Predicate = TemporalPredicate<TemporalInfo, Edge>;
  using PredicateKind = typename Predicate::Kind;

  explicit IntervalTreeContainer(uintV n) : n_(n), trees_(n), adj_(n) {}
  const parlay::sequence<Edge>& get_edges_ref(uintV u) const { return adj_[u]; }

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }

  void init(const parlay::sequence<Edge>& edges) {
    // Sort by u to group outgoing edges.
    parlay::sequence<Edge> all = edges;
    parlay::sort_inplace(all, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) return a.u < b.u;
      if (a.temporal_info.first != b.temporal_info.first)
        return a.temporal_info.first < b.temporal_info.first;
      if (a.temporal_info.second != b.temporal_info.second)
        return a.temporal_info.second < b.temporal_info.second;
      return a.v < b.v;
    });

    m_ = all.size();

    trees_ = parlay::sequence<CenteredIntervalTree<Edge>>(n_);
    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);

    // Build ranges per u (start[u] = first index for u; start[u+1] = end)
    parlay::sequence<size_t> start(n_ + 1);
    size_t i = 0;
    for (uintV u = 0; u < n_; u++) {
      start[u] = i;
      while (i < all.size() && all[i].u == u) i++;
    }
    start[n_] = all.size();

    parlay::parallel_for(0, (size_t)n_, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t l = start[u], r = start[u + 1];
      if (l >= r) {
        adj_[u] = parlay::sequence<Edge>();
        trees_[u].Build(adj_[u]);
        return;
      }

      // FIX: cut() returns slice, cannot assign to sequence directly.
      parlay::sequence<Edge> local(r - l);
      for (size_t j = 0; j < r - l; j++) local[j] = all[l + j];

      adj_[u] = std::move(local);
      trees_[u].Build(adj_[u]);
    });
  }

  // All outgoing edges (no predicate filtering)
  parlay::sequence<Edge> get_edges(uintV u) const { return adj_[u]; }

  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover, PredicateKind::kCustom};
  }

  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    size_t cnt = 0;
    query_impl(u, predicates, [&](const Edge&) { cnt++; });
    return cnt;
  }

  // IMPORTANT: temporal_graph.h calls container_.query(u, predicates)
  parlay::sequence<Edge> query(uintV u, const std::vector<Predicate>& predicates) const {
    parlay::sequence<Edge> out;
    query_impl(u, predicates, [&](const Edge& e) { out.push_back(e); });
    return out;
  }
  
template <typename Visitor>
void for_each(uintV u, const std::vector<Predicate>& predicates, Visitor&& vis) const {
  query_impl(u, predicates, std::forward<Visitor>(vis));
}


  void ReadFromPbbsFile(const std::string& filename) {
    std::ifstream ifs(filename);
    if (!ifs) throw std::runtime_error("IntervalTreeContainer::ReadFromPbbsFile: cannot open file");

    parlay::sequence<Edge> edges;
    uintV u, v;
    uintT l, r;
    Weight w = (Weight)1;
    uintV maxv = 0;

    std::string line;
    while (std::getline(ifs, line)) {
      if (line.empty()) continue;
      std::stringstream ss(line);
      if (!(ss >> u >> v >> l >> r)) continue;
      if (!(ss >> w)) w = (Weight)1;
      edges.push_back(Edge{u, v, w, {l, r}});
      maxv = std::max(maxv, std::max(u, v));
    }

    n_ = maxv + 1;
    trees_ = parlay::sequence<CenteredIntervalTree<Edge>>(n_);
    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);
    init(edges);
  }

 private:
  template <typename Visitor>
  void query_impl(uintV u, const std::vector<Predicate>& predicates, Visitor vis) const {
    if (predicates.empty()) {
      for (const auto& e : adj_[u]) vis(e);
      return;
    }

    bool has_cover = false;
    uintT t = 0;

    for (const auto& p : predicates) {
      if (p.kind() == PredicateKind::kCover) {
        has_cover = true;
        // NOTE: predicate.h must provide Timestamp ts() const { return ts_; }
        t = (uintT)p.ts();
        break;
      }
    }

    auto pass_all = [&](const Edge& e) -> bool {
      return MatchAllPredicates(predicates, e);
    };

    if (has_cover) {
      trees_[u].Stab(t, pass_all, vis);
    } else {
      for (const auto& e : adj_[u]) {
        if (pass_all(e)) vis(e);
      }
    }
  }

  uintV n_ = 0;
  size_t m_ = 0;
  parlay::sequence<CenteredIntervalTree<Edge>> trees_;
  parlay::sequence<parlay::sequence<Edge>> adj_;
};

#endif  // INTERVAL_TREE_H_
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
