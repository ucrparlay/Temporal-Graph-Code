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


using Clock = std::chrono::steady_clock;

inline double secondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
}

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
// BuildRec assumes `intervals` is already sorted by nondecreasing start time, 
// and the stable partition preserves this order recursively, so `cross_seq` needs no extra start-time sort.
  int BuildRec(const parlay::sequence<Edge>& intervals) {
    const int id = static_cast<int>(nodes_.size());
    nodes_.push_back(Node{});

    if (intervals.size() <= leaf_cutoff_) {
      nodes_[id].is_leaf = true;
      nodes_[id].leaf_off = leaf_edges_.size();
      nodes_[id].leaf_len = intervals.size();
      leaf_edges_.append(intervals);
      return id;
    }

    nodes_[id].center = ChooseCenter(intervals);

    parlay::sequence<Edge> left_seq, right_seq, cross_seq;


      auto cls = parlay::tabulate(intervals.size(), [&](size_t i) -> uint8_t {
        const Edge& e = intervals[i];
        if (EdgeEd(e) < nodes_[id].center) return 0;
        if (EdgeSt(e) > nodes_[id].center) return 1;
        return 2;
      });

      left_seq = parlay::pack(
          intervals,
          parlay::tabulate(intervals.size(),
                          [&](size_t i) { return cls[i] == 0; }));

      right_seq = parlay::pack(
          intervals,
          parlay::tabulate(intervals.size(),
                          [&](size_t i) { return cls[i] == 1; }));

      cross_seq = parlay::pack(
          intervals,
          parlay::tabulate(intervals.size(),
                          [&](size_t i) { return cls[i] == 2; }));
  

   nodes_[id].start_off = start_edges_.size();
nodes_[id].start_len = cross_seq.size();


    start_edges_.append(cross_seq);

    nodes_[id].end_off = end_edges_.size();
    nodes_[id].end_len = cross_seq.size();
    {
      parlay::sequence<Edge> cross_by_end = cross_seq;  
      parlay::sort_inplace(cross_by_end, [](const Edge& a, const Edge& b) {
        const uintT ae = EdgeEd(a), be = EdgeEd(b);
        if (ae != be) return ae > be;
        const uintT as = EdgeSt(a), bs = EdgeSt(b);
        return as > bs;
      });
      end_edges_.append(cross_by_end);
    }

    int left_id = left_seq.empty() ? -1 : BuildRec(left_seq);
    int right_id = right_seq.empty() ? -1 : BuildRec(right_seq);

    nodes_[id].left = left_id;
    nodes_[id].right = right_id;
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

  const size_t m = intervals.size();
  if (m == 0) {
    nodes_.reserve(1);
    nodes_.push_back(Node{});
    nodes_[0].is_leaf = true;
    nodes_[0].leaf_off = 0;
    nodes_[0].leaf_len = 0;
    return;
  }


  start_edges_.reserve(m);
  end_edges_.reserve(m);
  leaf_edges_.reserve(m);


  const size_t est_nodes =
      std::max<size_t>(1, 4 * (m / std::max<size_t>(1, leaf_cutoff_)) + 16);
  nodes_.reserve(est_nodes);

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
    auto t0=Clock::now();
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
    auto t1=Clock::now();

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

    auto t2=Clock::now();

    parlay::parallel_for(0, (size_t)n_, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t l = start[u], r = start[u + 1];
      if (l >= r) {
        //adj_[u] = parlay::sequence<Edge>();
        //trees_[u].Build(adj_[u]);
        return;
      }

      // FIX: cut() returns slice, cannot assign to sequence directly.
      parlay::sequence<Edge> local(r - l);
      for (size_t j = 0; j < r - l; j++) local[j] = all[l + j];

      adj_[u] = std::move(local);
      trees_[u].Build(adj_[u]);
    });
    auto t3=Clock::now();
    
     std::cout<<" --- build IvGraph --- "<<secondsSince(t0, t1)<<" seconds to sort edges by (u,st,ed,v)\n";
     std::cout<<" --- build IvGraph --- "<<secondsSince(t1, t2)<<" seconds to build start index\n";
     std::cout<<" --- build IvGraph --- "<<secondsSince(t2, t3)<<" seconds to build trees and adj\n";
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
