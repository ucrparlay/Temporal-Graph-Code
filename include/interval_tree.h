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
#include <limits>
#include <vector>

#include "io.h"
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

static constexpr size_t kDefaultLeafCutoff = 256;
static constexpr size_t kTreeThreshold = 512;
static constexpr size_t kParallelThreshold = 2048;
static constexpr size_t kGrainSize = 1000;
template <typename Edge>
class CenteredIntervalTree {
 private:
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
      static_assert(has_st_ed<Edge>::value ||
                        has_temporal_info_st_ed<Edge>::value ||
                        has_temporal_info_pair<Edge>::value,
                    "CenteredIntervalTree<Edge>: Edge must have (st,ed) or "
                    "temporal_info.(st,ed) or temporal_info.(first,second)");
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
      static_assert(has_st_ed<Edge>::value ||
                        has_temporal_info_st_ed<Edge>::value ||
                        has_temporal_info_pair<Edge>::value,
                    "CenteredIntervalTree<Edge>: Edge must have (st,ed) or "
                    "temporal_info.(st,ed) or temporal_info.(first,second)");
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
    size_t start_off = 0, start_len = 0;
    size_t end_off = 0, end_len = 0;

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

    if (n >= kParallelThreshold) {
      parlay::parallel_for(0, n, [&](size_t i) {
        endpoints[2 * i] = EdgeSt(intervals[i]);
        endpoints[2 * i + 1] = EdgeEd(intervals[i]);
      });
    } else {
      for (size_t i = 0; i < n; ++i) {
        endpoints[2 * i] = EdgeSt(intervals[i]);
        endpoints[2 * i + 1] = EdgeEd(intervals[i]);
      }
    }

    auto* begin = endpoints.data();
    auto* mid = begin + endpoints.size() / 2;
    std::nth_element(begin, mid, begin + endpoints.size());
    return *mid;
  }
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

    left_seq.reserve(intervals.size() / 2);
    right_seq.reserve(intervals.size() / 2);
    cross_seq.reserve(intervals.size());

    for (const auto& e : intervals) {
      if (EdgeEd(e) < nodes_[id].center) {
        left_seq.push_back(e);
      } else if (EdgeSt(e) > nodes_[id].center) {
        right_seq.push_back(e);
      } else {
        cross_seq.push_back(e);
      }
    }

    nodes_[id].start_off = start_edges_.size();
    nodes_[id].start_len = cross_seq.size();

    start_edges_.append(cross_seq);

    // start_edges_.append(cross_seq);

    nodes_[id].end_off = end_edges_.size();
    nodes_[id].end_len = cross_seq.size();
    {
      if (cross_seq.size() >= kParallelThreshold) {
        parlay::sort_inplace(cross_seq, [](const Edge& a, const Edge& b) {
          return EdgeEd(a) > EdgeEd(b);
        });
      } else {
        std::sort(
            cross_seq.begin(), cross_seq.end(),
            [](const Edge& a, const Edge& b) { return EdgeEd(a) > EdgeEd(b); });
      }
      end_edges_.append(cross_seq);
    }

    int left_id = left_seq.empty() ? -1 : BuildRec(left_seq);
    int right_id = right_seq.empty() ? -1 : BuildRec(right_seq);

    nodes_[id].left = left_id;
    nodes_[id].right = right_id;
    return id;
  }

  static size_t StartPrefixLength(const Edge* edges, size_t n, uintT t) {
    size_t lo = 0;
    size_t hi = n;

    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;

      if (EdgeSt(edges[mid]) <= t) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }

    return lo;
  }

  static size_t EndPrefixLength(const Edge* edges, size_t n, uintT t) {
    size_t lo = 0;
    size_t hi = n;

    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if (EdgeEd(edges[mid]) >= t) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo;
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
        if (pred(e)) visit(e);
      }
      StabNode(node.left, t, pred, visit);
    } else if (t > node.center) {
      const Edge* eb = end_edges_.data() + node.end_off;
      for (size_t i = 0; i < node.end_len; i++) {
        const Edge& e = eb[i];
        if (EdgeEd(e) < t) break;
        if (pred(e)) visit(e);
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
  void StabNodeParallel(int id, uintT t, PredFn& pred, VisitFn& visit) const {
    if (id < 0) return;
    const Node& node = nodes_[id];

    if (node.is_leaf) {
      const Edge* base = leaf_edges_.data() + node.leaf_off;

      for (size_t i = 0; i < node.leaf_len; ++i) {
        const Edge& e = base[i];

        if (Contains(e, t) && pred(e)) {
          visit(e);
        }
      }

      return;
    }

    if (t < node.center) {
      const Edge* sb = start_edges_.data() + node.start_off;

      const size_t len = StartPrefixLength(sb, node.start_len, t);

      if (len >= kParallelThreshold) {
        parlay::parallel_for(
            0, len,
            [&](size_t i) {
              const Edge& e = sb[i];
              if (pred(e)) {
                visit(e);
              }
            },
            kGrainSize);
      } else {
        for (size_t i = 0; i < len; ++i) {
          const Edge& e = sb[i];
          if (pred(e)) {
            visit(e);
          }
        }
      }
      StabNodeParallel(node.left, t, pred, visit);
      return;
    }

    if (t > node.center) {
      const Edge* eb = end_edges_.data() + node.end_off;

      const size_t len = EndPrefixLength(eb, node.end_len, t);

      if (len >= kParallelThreshold) {
        parlay::parallel_for(
            0, len,
            [&](size_t i) {
              const Edge& e = eb[i];

              if (pred(e)) {
                visit(e);
              }
            },
            kGrainSize);
      } else {
        for (size_t i = 0; i < len; ++i) {
          const Edge& e = eb[i];

          if (pred(e)) {
            visit(e);
          }
        }
      }

      StabNodeParallel(node.right, t, pred, visit);

      return;
    }

    const Edge* sb = start_edges_.data() + node.start_off;

    const size_t len = node.start_len;

    if (len >= kParallelThreshold) {
      parlay::parallel_for(
          0, len,
          [&](size_t i) {
            const Edge& e = sb[i];

            if (pred(e)) {
              visit(e);
            }
          },
          kGrainSize);
    } else {
      for (size_t i = 0; i < len; ++i) {
        const Edge& e = sb[i];

        if (pred(e)) {
          visit(e);
        }
      }
    }
  }

  template <typename MatchFn>
  static size_t ExponentialPrefixLength(
      const Edge* edges, size_t n, MatchFn&& match) {
    if (n == 0) return 0;

    size_t lo = 0;
    size_t hi = 1;

    while (hi < n && match(edges[hi - 1])) {
      lo = hi;
      hi = (hi > n / 2) ? n : 2 * hi;
    }

    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;

      if (match(edges[mid])) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }

    return lo;
  }

  template <typename PredFn, typename VisitFn>
  void StabNodeParallelWE(
      int id, uintT t,
      PredFn& pred, VisitFn& visit) const {
    if (id < 0) return;

    int path[std::numeric_limits<size_t>::digits + 1];
    size_t path_len = 0;

    while (id >= 0) {
      path[path_len++] = id;

      const Node& node = nodes_[id];

      if (node.is_leaf || t == node.center) {
        break;
      }

      id = (t < node.center)
               ? node.left
               : node.right;
    }

    auto process_node = [&](size_t j) {
      const Node& node = nodes_[path[j]];

      if (node.is_leaf) {
        if (node.leaf_len == 0) return;

        const Edge* base =
            leaf_edges_.data() + node.leaf_off;

        for (size_t i = 0; i < node.leaf_len; ++i) {
          const Edge& e = base[i];

          if (Contains(e, t) && pred(e)) {
            visit(e);
          }
        }

        return;
      }

      const Edge* base;
      size_t len;

      if (t < node.center) {
        if (node.start_len == 0) return;

        base = start_edges_.data() + node.start_off;

        len = ExponentialPrefixLength(
            base, node.start_len,
            [&](const Edge& e) {
              return EdgeSt(e) <= t;
            });

      } else if (t > node.center) {
        if (node.end_len == 0) return;

        base = end_edges_.data() + node.end_off;

        len = ExponentialPrefixLength(
            base, node.end_len,
            [&](const Edge& e) {
              return EdgeEd(e) >= t;
            });

      } else {
        if (node.start_len == 0) return;

        base = start_edges_.data() + node.start_off;
        len = node.start_len;
      }

      auto report = [&](size_t i) {
        const Edge& e = base[i];

        if (pred(e)) {
          visit(e);
        }
      };

      if (len >= kParallelThreshold) {
        parlay::parallel_for(
            0, len, report, kGrainSize);
      } else {
        for (size_t i = 0; i < len; ++i) {
          report(i);
        }
      }
    };

    if (path_len == 1) {
      process_node(0);
    } else {
      parlay::parallel_for(
          0, path_len, process_node, 1);
    }
  }


  template <typename PredFn, typename VisitFn>
  void OverlapNode(int id, uintT qs, uintT qe, PredFn&& pred,
                   VisitFn&& visit) const {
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
  explicit CenteredIntervalTree(size_t leaf_cutoff)
      : leaf_cutoff_(leaf_cutoff) {}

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
  size_t index_dynamic_bytes() const {
    return nodes_.size() * sizeof(Node)
         + start_edges_.size() * sizeof(Edge)
         + end_edges_.size() * sizeof(Edge)
         + leaf_edges_.size() * sizeof(Edge);
}

  bool Empty() const { return nodes_.empty(); }

  template <typename PredFn, typename VisitFn>
  void Stab(uintT t, PredFn&& pred, VisitFn&& visit) const {
    if (nodes_.empty()) return;
    StabNode(0, t, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }

  template <typename VisitFn>
  void Stab(uintT t, VisitFn&& visit) const {
    if (nodes_.empty()) return;

    auto always_true = [](const Edge&) { return true; };

    StabNode(0, t, always_true, std::forward<VisitFn>(visit));
  }
  template <typename PredFn, typename VisitFn>
  void StabParallel(uintT t, PredFn&& pred, VisitFn&& visit) const {
    if (nodes_.empty()) return;

    // Keep local objects alive for the entire recursive traversal.
    auto pred_fn = std::forward<PredFn>(pred);
    auto visit_fn = std::forward<VisitFn>(visit);

    StabNodeParallel(0, t, pred_fn, visit_fn);
  }

  template <typename VisitFn>
  void StabParallel(uintT t, VisitFn&& visit) const {
    if (nodes_.empty()) return;

    auto always_true = [](const Edge&) { return true; };

    auto visit_fn = std::forward<VisitFn>(visit);

    StabNodeParallel(0, t, always_true, visit_fn);
  }

  template <typename PredFn, typename VisitFn>
  void Overlap(uintT qs, uintT qe, PredFn&& pred, VisitFn&& visit) const {
    if (nodes_.empty()) return;
    if (qs > qe) std::swap(qs, qe);
    OverlapNode(0, qs, qe, std::forward<PredFn>(pred),
                std::forward<VisitFn>(visit));
  }

  template <typename PredFn, typename VisitFn>
  void ForEachStab(uintT t, PredFn&& pred, VisitFn&& visit) const {
    Stab(t, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }

  template <typename PredFn, typename VisitFn>
  void ForEachOverlap(uintT qs, uintT qe, PredFn&& pred,
                      VisitFn&& visit) const {
    Overlap(qs, qe, std::forward<PredFn>(pred), std::forward<VisitFn>(visit));
  }
};


template <typename Weight>
class IntervalTreeContainer {
 public:
  using TemporalInfo = TimeInterval;
  using Edge = TemporalEdge<Weight, TemporalInfo>;
  using Predicate = TemporalPredicate<TemporalInfo, Edge>;
  using PredicateKind = typename Predicate::Kind;
  parlay::sequence<uint8_t> has_tree_;

  explicit IntervalTreeContainer(uintV n) : n_(n), trees_(n), adj_(n) {}
  const parlay::sequence<Edge>& get_edges_ref(uintV u) const { return adj_[u]; }

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }
  size_t out_degree(uintV u) const { return adj_[u].size(); }

  void init(const parlay::sequence<Edge>& edges) {
    auto t0 = Clock::now();
    parlay::sequence<Edge> all = edges;
    parlay::sort_inplace(all, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) return a.u < b.u;
      return a.temporal_info.first < b.temporal_info.first;
    });

    m_ = all.size();
    auto t1 = Clock::now();
    std::cout << " --- build IvGraph --- " << secondsSince(t0, t1)
              << " seconds to sort edges by (u,st,ed,v)\n";

    trees_ = parlay::sequence<CenteredIntervalTree<Edge>>(n_);
    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);

    parlay::sequence<size_t> start(n_ + 1);

    parlay::parallel_for(0, n_, [&](size_t u) {
      auto it =
          std::lower_bound(all.begin(), all.end(), (uintV)u,
                           [&](const Edge& e, uintV x) { return e.u < x; });
      start[u] = it - all.begin();
    });
    start[n_] = all.size();

    auto t2 = Clock::now();
    std::cout << " --- build IvGraph --- " << secondsSince(t1, t2)
              << " seconds to build start index\n";

    std::vector<std::pair<size_t, size_t>> blocks;
    blocks.reserve(n_);

    for (size_t u = 0; u < (size_t)n_;) {
      size_t deg_u = start[u + 1] - start[u];

      if (deg_u >= kParallelThreshold) {
        blocks.emplace_back(u, u + 1);
        ++u;
        continue;
      }

      size_t v = u;
      size_t acc_deg = 0;
      while (v < (size_t)n_ && acc_deg < kParallelThreshold) {
        acc_deg += start[v + 1] - start[v];
        ++v;
      }

      if (v == u) ++v;

      blocks.emplace_back(u, v);
      u = v;
    }
    auto t3 = Clock::now();
    std::cout << " --- build IvGraph --- " << secondsSince(t2, t3)
              << " seconds to determine blocks for parallel build\n";
    has_tree_ = parlay::sequence<uint8_t>(n_, 0);

    parlay::parallel_for(
        0, blocks.size(),
        [&](size_t bi) {
          auto [ub, ue] = blocks[bi];

          for (size_t uu = ub; uu < ue; ++uu) {
            uintV u = (uintV)uu;
            size_t l = start[u], r = start[u + 1];
            size_t deg = r - l;

            if (deg == 0) continue;

            adj_[u] = parlay::sequence<Edge>(deg);

            if (deg >= kParallelThreshold) {
              parlay::parallel_for(0, deg,
                                   [&](size_t j) { adj_[u][j] = all[l + j]; });

            } else {
              std::copy(all.begin() + l, all.begin() + r, adj_[u].begin());
            }

            if (deg > kTreeThreshold) {
              trees_[u].Build(adj_[u]);
              has_tree_[u] = 1;
            }
          }
        },
        1);
    auto t4 = Clock::now();
    std::cout << " --- build IvGraph --- "

              << secondsSince(t3, t4)

              << " seconds to build trees and adj\n";
  }

  parlay::sequence<Edge> get_edges(uintV u) const { return adj_[u]; }

  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover, PredicateKind::kCustom};
  }
  size_t index_size_bytes() const {
    size_t bytes = 0;

    bytes += trees_.size() * sizeof(CenteredIntervalTree<Edge>);

    bytes += has_tree_.size() * sizeof(uint8_t);

    for (size_t u = 0; u < trees_.size(); ++u) {
        bytes += trees_[u].index_dynamic_bytes();
    }

    return bytes;
}
  size_t num_neighbors(uintV u,
                       const std::vector<Predicate>& predicates) const {
    size_t cnt = 0;
    query_impl(u, predicates, [&](const Edge&) { cnt++; });
    return cnt;
  }

  parlay::sequence<Edge> query(uintV u,
                               const std::vector<Predicate>& predicates) const {
    parlay::sequence<Edge> out;
    query_impl(u, predicates, [&](const Edge& e) { out.push_back(e); });
    return out;
  }

  template <typename Visitor>
  void for_each(uintV u, const std::vector<Predicate>& predicates,
                Visitor&& vis) const {
    query_impl(u, predicates, std::forward<Visitor>(vis));
  }

  template <typename Visitor>
  void for_each_cover(uintV u, uintT t, Visitor&& vis) const {
    if (has_tree_[u]) {
      trees_[u].Stab(t, std::forward<Visitor>(vis));
    } else {
      const auto& edges = adj_[u];
      for (const auto& e : edges) {
        if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
          vis(e);
        }
      }
    }
  }
  template <typename Visitor>
  void for_each_cover_parallel(uintV u, uintT t, Visitor&& vis) const {
    if (has_tree_[u]) {
      trees_[u].StabParallel(t, std::forward<Visitor>(vis));
      return;
    }

    const auto& edges = adj_[u];
    const size_t d = edges.size();

    if (d >= kParallelThreshold) {
      parlay::parallel_for(
          0, d,
          [&](size_t i) {
            const auto& e = edges[i];

            if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
              vis(e);
            }
          },
          kGrainSize);

    } else {
      for (const auto& e : edges) {
        if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
          vis(e);
        }
      }
    }
  }
  template <class Visitor>
inline void for_each_parallel(
    uintV u,
    const std::vector<Predicate>& predicates,
    Visitor&& vis) const {

  if (predicates.size() == 1 &&
      predicates[0].kind() == PredicateKind::kCover) {

    for_each_cover_parallel(
        u,
        static_cast<uintT>(predicates[0].ts()),
        std::forward<Visitor>(vis));
    return;
  }

  for_each(u, predicates, std::forward<Visitor>(vis));
}
  void ReadFromPbbsFile(const std::string& filename) {
    std::ifstream ifs(filename);
    if (!ifs)
      throw std::runtime_error(
          "IntervalTreeContainer::ReadFromPbbsFile: cannot open file");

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
  void query_impl(uintV u, const std::vector<Predicate>& predicates,
                  Visitor&& vis) const {
    if (predicates.empty()) {
      for (const auto& e : adj_[u]) vis(e);
      return;
    }

    bool has_cover = false;
    uintT t = 0;

    for (const auto& p : predicates) {
      if (p.kind() == PredicateKind::kCover) {
        has_cover = true;
        t = (uintT)p.ts();
        break;
      }
    }

    auto pass_all = [&](const Edge& e) -> bool {
      return MatchAllPredicates(predicates, e);
    };

    if (has_cover && has_tree_[u]) {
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
