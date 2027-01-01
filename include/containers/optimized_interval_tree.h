#ifndef OPTIMIZED_INTERVAL_TREE_H_
#define OPTIMIZED_INTERVAL_TREE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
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

// Flat-array blocked interval-tree container for interval temporal graphs
// (ParTG-IT, Section 4.2.1 of the ParTG paper).
//
// Design overview:
//   - All vertices' outgoing interval edges are first grouped into a flat CSR
//     (raw_offsets_, raw_edges_; 12 B/edge) with each adjacency list sorted by
//     start time `st`.
//   - Low-degree vertices (deg <= kTreeThreshold, default 512) build no tree
//     at all; Cover(t) and Overlap(qs, qe) scan their contiguous start-sorted
//     slice directly with early exit once `st > t` (or `st > qe`).
//   - High-degree hub vertices (deg > kTreeThreshold) build a centered interval
//     tree with leaf blocking (kDefaultLeafCutoff = 256, leaves also kept
//     sorted by `st`). All hub trees across the graph are packed into four
//     global flat arrays indexed by integer offsets (zero heap pointers):
//       * nodes_       : 24 B per internal or leaf FlatNode
//       * start_edges_ :  8 B per crossing entry, sorted ascending by `st`
//       * end_edges_   :  8 B per crossing entry, sorted descending by `ed`
//       * leaf_edges_  : 12 B per leaf entry, sorted ascending by `st`
//   - Two-level parallelism:
//       * Build: parallel integer sort by source `u`, two-level parallel sort
//         by `st`, and parallel top-down median-sampled partitioning plus
//         parallel `byEnd` radix sort for hubs (deg >= kBuildParThreshold).
//       * Query: for_each_cover_parallel collects the O(log d_u) root-to-leaf
//         chain, finds each internal node's matching prefix length via
//         exponential search (exp_prefix_len), and processes prefixes in
//         parallel concurrently across path levels.
//
// Note: Compact edge records (RawEdge/KeyedEdge) optimize for unweighted
// interval graphs (32-bit vertex/timestamp IDs; reconstructed weights default
// to 1 / Weight{}). index_size_bytes() reports auxiliary tree index bytes
// (root_id_, nodes_, start_edges_, end_edges_, leaf_edges_), excluding the
// base raw CSR storage, consistent with CSR and CPAM index accounting.
template <typename Weight>
class OptimizedIntervalTreeContainer {
 public:
  using TemporalInfo = TimeInterval;
  using Edge = TemporalEdge<Weight, TemporalInfo>;
  using Predicate = TemporalPredicate<TemporalInfo, Edge>;
  using PredicateKind = typename Predicate::Kind;

  // Leaf-block cutoff B (stop recursing when subproblem has <= B edges).
  static constexpr size_t kDefaultLeafCutoff = 256;
  // Degree threshold B_tree (vertices with deg <= B_tree stay flat in CSR).
  static constexpr size_t kTreeThreshold = 512;
  // Minimum prefix/degree size to fork internal query parallelism.
  static constexpr size_t kParallelThreshold = 2048;
  // Minimum subproblem size to fork internal parallel build recursion.
  static constexpr size_t kBuildParThreshold = 4096;
  static constexpr size_t kGrainSize = 1000;
  static constexpr int32_t kLeafSentinel = -2;
  static constexpr int32_t kNullNode = -1;

  struct RawEdge {
    uintV v;
    uintT st;
    uintT ed;
  };  // 12 bytes

  struct KeyedEdge {
    uintV v;
    uintT key;  // `st` in start_edges_, `ed` in end_edges_
  };  // 8 bytes

  struct FlatNode {
    uint64_t off;     // start_off == end_off for internal; leaf_off for leaf
    uintT center;     // split center (internal only)
    uint32_t len;     // start_len == end_len for internal; leaf_len for leaf
    int32_t left;     // kLeafSentinel if leaf, kNullNode if empty
    int32_t right;    // kNullNode if empty

    inline bool is_leaf() const { return left == kLeafSentinel; }
  };  // 24 bytes

 private:
  struct UEdge {
    uintV u;
    uintV v;
    uintT st;
    uintT ed;
  };  // 16 bytes

  // Per-hub temporary build buffer before packing into the 4 global flat arrays.
  struct SubTree {
    std::vector<FlatNode> nodes;
    std::vector<KeyedEdge> start_edges;
    std::vector<KeyedEdge> end_edges;
    std::vector<RawEdge> leaf_edges;
  };

  static inline Weight default_weight() {
    if constexpr (std::is_arithmetic_v<Weight>) {
      return static_cast<Weight>(1);
    } else {
      return Weight{};
    }
  }

  static inline Edge make_raw_edge(uintV u, const RawEdge& r) {
    return Edge{u, r.v, default_weight(), {r.st, r.ed}};
  }

  static inline Edge make_keyed_edge(uintV u, const KeyedEdge& k) {
    return Edge{u, k.v, default_weight(), {k.key, k.key}};
  }

  // Exact median of 2n interval endpoints for smaller subproblems.
  static inline uintT choose_center_small(const RawEdge* ptr, size_t n) {
    std::vector<uintT> endpoints(2 * n);
    for (size_t i = 0; i < n; ++i) {
      endpoints[2 * i] = ptr[i].st;
      endpoints[2 * i + 1] = ptr[i].ed;
    }
    auto mid = endpoints.begin() + endpoints.size() / 2;
    std::nth_element(endpoints.begin(), mid, endpoints.end());
    return *mid;
  }

  // Sampled median of 2048 endpoints for large parallel hub subproblems.
  static inline uintT choose_center_sampled(const RawEdge* ptr, size_t n) {
    constexpr size_t kSamples = 1024;
    if (n <= kSamples) return choose_center_small(ptr, n);
    uintT endpoints[2 * kSamples];
    const size_t step = n / kSamples;
    for (size_t i = 0; i < kSamples; ++i) {
      const size_t idx = (i * step + ((i * 2654435761u) % step)) % n;
      endpoints[2 * i] = ptr[idx].st;
      endpoints[2 * i + 1] = ptr[idx].ed;
    }
    std::nth_element(endpoints, endpoints + kSamples, endpoints + 2 * kSamples);
    return endpoints[kSamples];
  }

  // Sequential recursive build into a local SubTree buffer.
  // Precondition: ptr[0..len) is sorted ascending by `st`; partitioning
  // preserves `st` order for start_edges, left_vec, right_vec, and leaves,
  // so only `end_edges` requires sorting.
  static int32_t build_seq_rec(const RawEdge* ptr, size_t len, SubTree& out) {
    const int32_t id = static_cast<int32_t>(out.nodes.size());
    out.nodes.push_back(FlatNode{0, 0, 0, kNullNode, kNullNode});

    if (len <= kDefaultLeafCutoff) {
      out.nodes[id].left = kLeafSentinel;
      out.nodes[id].off = out.leaf_edges.size();
      out.nodes[id].len = static_cast<uint32_t>(len);
      out.leaf_edges.insert(out.leaf_edges.end(), ptr, ptr + len);
      return id;
    }

    const uintT center = choose_center_small(ptr, len);
    std::vector<RawEdge> left_vec, right_vec;
    left_vec.reserve(len / 2);
    right_vec.reserve(len / 2);

    const uint64_t cross_off = out.start_edges.size();
    uint32_t cross_cnt = 0;
    for (size_t i = 0; i < len; ++i) {
      const RawEdge& e = ptr[i];
      if (e.ed < center) {
        left_vec.push_back(e);
      } else if (e.st > center) {
        right_vec.push_back(e);
      } else {
        out.start_edges.push_back(KeyedEdge{e.v, e.st});
        out.end_edges.push_back(KeyedEdge{e.v, e.ed});
        ++cross_cnt;
      }
    }

    // Degenerate guard (cannot trigger when center is an actual endpoint).
    if (cross_cnt == 0 && (left_vec.size() == len || right_vec.size() == len)) {
      out.nodes[id].left = kLeafSentinel;
      out.nodes[id].off = out.leaf_edges.size();
      out.nodes[id].len = static_cast<uint32_t>(len);
      out.leaf_edges.insert(out.leaf_edges.end(), ptr, ptr + len);
      return id;
    }

    std::sort(out.end_edges.begin() + cross_off,
              out.end_edges.begin() + cross_off + cross_cnt,
              [](const KeyedEdge& a, const KeyedEdge& b) { return a.key > b.key; });

    out.nodes[id].center = center;
    out.nodes[id].off = cross_off;
    out.nodes[id].len = cross_cnt;

    const int32_t left_id =
        left_vec.empty() ? kNullNode : build_seq_rec(left_vec.data(), left_vec.size(), out);
    const int32_t right_id =
        right_vec.empty() ? kNullNode : build_seq_rec(right_vec.data(), right_vec.size(), out);

    out.nodes[id].left = left_id;
    out.nodes[id].right = right_id;
    return id;
  }

  static void append_subtree(SubTree& dst, const SubTree& src, int32_t& out_root) {
    if (src.nodes.empty()) {
      out_root = kNullNode;
      return;
    }
    const int32_t node_shift = static_cast<int32_t>(dst.nodes.size());
    const uint64_t cross_shift = dst.start_edges.size();
    const uint64_t leaf_shift = dst.leaf_edges.size();
    out_root = node_shift;

    dst.nodes.reserve(dst.nodes.size() + src.nodes.size());
    for (FlatNode nd : src.nodes) {
      if (nd.is_leaf()) {
        nd.off += leaf_shift;
      } else {
        nd.off += cross_shift;
        if (nd.left >= 0) nd.left += node_shift;
        if (nd.right >= 0) nd.right += node_shift;
      }
      dst.nodes.push_back(nd);
    }
    dst.start_edges.insert(dst.start_edges.end(), src.start_edges.begin(), src.start_edges.end());
    dst.end_edges.insert(dst.end_edges.end(), src.end_edges.begin(), src.end_edges.end());
    dst.leaf_edges.insert(dst.leaf_edges.end(), src.leaf_edges.begin(), src.leaf_edges.end());
  }

  // Parallel recursive build for large hub subproblems (input sorted by `st`).
  static SubTree build_par_rec(const RawEdge* ptr, size_t len) {
    SubTree out;
    if (len < kBuildParThreshold) {
      out.nodes.reserve(std::max<size_t>(1, 4 * (len / kDefaultLeafCutoff) + 8));
      out.start_edges.reserve(len);
      out.end_edges.reserve(len);
      out.leaf_edges.reserve(len);
      build_seq_rec(ptr, len, out);
      return out;
    }

    const uintT center = choose_center_sampled(ptr, len);

    auto tags = parlay::sequence<uint8_t>::uninitialized(len);
    parlay::parallel_for(0, len, [&](size_t i) {
      const RawEdge& e = ptr[i];
      if (e.ed < center) tags[i] = 0;
      else if (e.st > center) tags[i] = 2;
      else tags[i] = 1;
    });

    auto left_seq = parlay::pack(
        parlay::make_slice(ptr, ptr + len),
        parlay::delayed_seq<bool>(len, [&](size_t i) { return tags[i] == 0; }));
    auto cross_seq = parlay::pack(
        parlay::make_slice(ptr, ptr + len),
        parlay::delayed_seq<bool>(len, [&](size_t i) { return tags[i] == 1; }));
    auto right_seq = parlay::pack(
        parlay::make_slice(ptr, ptr + len),
        parlay::delayed_seq<bool>(len, [&](size_t i) { return tags[i] == 2; }));
    tags = parlay::sequence<uint8_t>();

    if (cross_seq.empty() && (left_seq.size() == len || right_seq.size() == len)) {
      out.nodes.push_back(FlatNode{0, 0, static_cast<uint32_t>(len), kLeafSentinel, kNullNode});
      out.leaf_edges.assign(ptr, ptr + len);
      return out;
    }

    const size_t cross_cnt = cross_seq.size();
    parlay::sequence<KeyedEdge> cross_end = parlay::tabulate(cross_cnt, [&](size_t i) {
      return KeyedEdge{cross_seq[i].v, cross_seq[i].ed};
    });
    if (cross_cnt >= kParallelThreshold) {
      parlay::integer_sort_inplace(
          cross_end, [](const KeyedEdge& e) -> uint32_t { return ~e.key; });
    } else {
      std::sort(cross_end.begin(), cross_end.end(),
                [](const KeyedEdge& a, const KeyedEdge& b) { return a.key > b.key; });
    }

    SubTree left_sub, right_sub;
    parlay::par_do(
        [&]() {
          if (!left_seq.empty()) left_sub = build_par_rec(left_seq.data(), left_seq.size());
        },
        [&]() {
          if (!right_seq.empty()) right_sub = build_par_rec(right_seq.data(), right_seq.size());
        });

    out.nodes.reserve(1 + left_sub.nodes.size() + right_sub.nodes.size());
    out.start_edges.reserve(cross_cnt + left_sub.start_edges.size() + right_sub.start_edges.size());
    out.end_edges.reserve(cross_cnt + left_sub.end_edges.size() + right_sub.end_edges.size());
    out.leaf_edges.reserve(left_sub.leaf_edges.size() + right_sub.leaf_edges.size());

    out.nodes.push_back(
        FlatNode{0, center, static_cast<uint32_t>(cross_cnt), kNullNode, kNullNode});
    out.start_edges.resize(cross_cnt);
    out.end_edges.resize(cross_cnt);
    if (cross_cnt >= kParallelThreshold) {
      parlay::parallel_for(0, cross_cnt, [&](size_t i) {
        out.start_edges[i] = KeyedEdge{cross_seq[i].v, cross_seq[i].st};
        out.end_edges[i] = cross_end[i];
      });
    } else {
      for (size_t i = 0; i < cross_cnt; ++i) {
        out.start_edges[i] = KeyedEdge{cross_seq[i].v, cross_seq[i].st};
        out.end_edges[i] = cross_end[i];
      }
    }

    int32_t lid = kNullNode, rid = kNullNode;
    append_subtree(out, left_sub, lid);
    append_subtree(out, right_sub, rid);
    out.nodes[0].left = lid;
    out.nodes[0].right = rid;
    return out;
  }

  // Exponential search: finds the matching prefix length k_x in O(log k_x) work/span.
  template <typename MatchFn>
  static inline size_t exp_prefix_len(const KeyedEdge* edges, size_t n, MatchFn&& match) {
    if (n == 0 || !match(edges[0])) return 0;
    size_t lo = 0;
    size_t hi = 1;
    while (hi < n && match(edges[hi])) {
      lo = hi;
      hi = (hi > n / 2) ? n : (hi << 1);
    }
    ++lo;
    while (lo < hi) {
      const size_t mid = lo + ((hi - lo) >> 1);
      if (match(edges[mid])) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo;
  }

  // Sequential root-to-leaf chain traversal for Cover(t).
  template <typename Visitor>
  inline void stab_seq(uintV u, int32_t id, uintT t, Visitor&& vis) const {
    const FlatNode* nds = nodes_.data();
    const KeyedEdge* se = start_edges_.data();
    const KeyedEdge* ee = end_edges_.data();
    const RawEdge* le = leaf_edges_.data();

    while (id >= 0) {
      const FlatNode& nd = nds[id];
      if (nd.is_leaf()) {
        const RawEdge* base = le + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          const RawEdge& r = base[i];
          if (r.st > t) break;
          if (t <= r.ed) vis(make_raw_edge(u, r));
        }
        return;
      }
      if (t < nd.center) {
        const KeyedEdge* base = se + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          if (base[i].key > t) break;
          vis(make_keyed_edge(u, base[i]));
        }
        id = nd.left;
      } else if (t > nd.center) {
        const KeyedEdge* base = ee + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          if (base[i].key < t) break;
          vis(make_keyed_edge(u, base[i]));
        }
        id = nd.right;
      } else {
        const KeyedEdge* base = se + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          vis(make_keyed_edge(u, base[i]));
        }
        return;
      }
    }
  }

  // Parallel Cover(t) query on high-degree hubs: collects the O(log d_u) path,
  // locates each node's matching prefix with exp_prefix_len, and iterates in parallel.
  template <typename Visitor>
  inline void stab_parallel(uintV u, int32_t root, uintT t, Visitor& vis) const {
    const FlatNode* nds = nodes_.data();
    const KeyedEdge* se = start_edges_.data();
    const KeyedEdge* ee = end_edges_.data();
    const RawEdge* le = leaf_edges_.data();

    int32_t path[64];
    size_t path_len = 0;
    int32_t id = root;
    while (id >= 0) {
      path[path_len++] = id;
      const FlatNode& nd = nds[id];
      if (nd.is_leaf() || t == nd.center) break;
      id = (t < nd.center) ? nd.left : nd.right;
    }

    auto process_node = [&](size_t j) {
      const FlatNode& nd = nds[path[j]];
      if (nd.is_leaf()) {
        const RawEdge* base = le + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          const RawEdge& r = base[i];
          if (r.st > t) break;
          if (t <= r.ed) vis(make_raw_edge(u, r));
        }
        return;
      }
      const KeyedEdge* base;
      size_t len;
      if (t < nd.center) {
        base = se + nd.off;
        len = exp_prefix_len(base, nd.len, [&](const KeyedEdge& e) { return e.key <= t; });
      } else if (t > nd.center) {
        base = ee + nd.off;
        len = exp_prefix_len(base, nd.len, [&](const KeyedEdge& e) { return e.key >= t; });
      } else {
        base = se + nd.off;
        len = nd.len;
      }
      if (len >= kParallelThreshold) {
        parlay::parallel_for(
            0, len, [&](size_t i) { vis(make_keyed_edge(u, base[i])); }, kGrainSize);
      } else {
        for (size_t i = 0; i < len; ++i) {
          vis(make_keyed_edge(u, base[i]));
        }
      }
    };

    if (path_len == 1) {
      process_node(0);
    } else {
      parlay::parallel_for(0, path_len, process_node, 1);
    }
  }

  // Output-insensitive degree count for Cover(t) using exp_prefix_len along the chain.
  inline size_t count_cover_tree(int32_t id, uintT t) const {
    const FlatNode* nds = nodes_.data();
    const KeyedEdge* se = start_edges_.data();
    const KeyedEdge* ee = end_edges_.data();
    const RawEdge* le = leaf_edges_.data();

    size_t cnt = 0;
    while (id >= 0) {
      const FlatNode& nd = nds[id];
      if (nd.is_leaf()) {
        const RawEdge* base = le + nd.off;
        const size_t len = nd.len;
        for (size_t i = 0; i < len; ++i) {
          if (base[i].st > t) break;
          if (t <= base[i].ed) ++cnt;
        }
        return cnt;
      }
      if (t < nd.center) {
        cnt += exp_prefix_len(se + nd.off, nd.len,
                              [&](const KeyedEdge& e) { return e.key <= t; });
        id = nd.left;
      } else if (t > nd.center) {
        cnt += exp_prefix_len(ee + nd.off, nd.len,
                              [&](const KeyedEdge& e) { return e.key >= t; });
        id = nd.right;
      } else {
        cnt += nd.len;
        return cnt;
      }
    }
    return cnt;
  }

  // Range overlap query Overlap(qs, qe) over the flat interval tree.
  template <typename Visitor>
  void overlap_rec(uintV u, int32_t id, uintT qs, uintT qe, Visitor& vis) const {
    if (id < 0) return;
    const FlatNode& nd = nodes_[id];
    if (nd.is_leaf()) {
      const RawEdge* base = leaf_edges_.data() + nd.off;
      const size_t len = nd.len;
      for (size_t i = 0; i < len; ++i) {
        const RawEdge& r = base[i];
        if (r.st > qe) break;
        if (r.ed >= qs) vis(make_raw_edge(u, r));
      }
      return;
    }
    if (qe < nd.center) {
      const KeyedEdge* base = start_edges_.data() + nd.off;
      const size_t len = nd.len;
      for (size_t i = 0; i < len; ++i) {
        if (base[i].key > qe) break;
        vis(make_keyed_edge(u, base[i]));
      }
      overlap_rec(u, nd.left, qs, qe, vis);
    } else if (qs > nd.center) {
      const KeyedEdge* base = end_edges_.data() + nd.off;
      const size_t len = nd.len;
      for (size_t i = 0; i < len; ++i) {
        if (base[i].key < qs) break;
        vis(make_keyed_edge(u, base[i]));
      }
      overlap_rec(u, nd.right, qs, qe, vis);
    } else {
      const KeyedEdge* base = start_edges_.data() + nd.off;
      const size_t len = nd.len;
      for (size_t i = 0; i < len; ++i) {
        vis(make_keyed_edge(u, base[i]));
      }
      overlap_rec(u, nd.left, qs, qe, vis);
      overlap_rec(u, nd.right, qs, qe, vis);
    }
  }

 public:
  explicit OptimizedIntervalTreeContainer(uintV n) : n_(n) {}

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }
  size_t out_degree(uintV u) const { return raw_offsets_[u + 1] - raw_offsets_[u]; }

  void init(const parlay::sequence<Edge>& edges) {
    m_ = edges.size();
    raw_offsets_ = parlay::sequence<size_t>(static_cast<size_t>(n_) + 1, 0);
    root_id_ = parlay::sequence<int32_t>(n_, kNullNode);
    nodes_.clear();
    start_edges_.clear();
    end_edges_.clear();
    leaf_edges_.clear();

    if (m_ == 0) {
      raw_edges_.clear();
      return;
    }

    // Phase 1: Parallel radix sort by source `u` into flat CSR, then sort each
    // adjacency list ascending by `st`.
    auto tmp = parlay::sequence<UEdge>::uninitialized(m_);
    parlay::parallel_for(0, m_, [&](size_t i) {
      const Edge& e = edges[i];
      tmp[i] = UEdge{e.u, e.v, e.temporal_info.first, e.temporal_info.second};
    });

    parlay::integer_sort_inplace(tmp, [](const UEdge& e) -> uint32_t { return e.u; });

    auto counts = parlay::sequence<size_t>(n_, 0);
    auto boundaries = parlay::pack_index<size_t>(parlay::delayed_seq<bool>(
        m_, [&](size_t i) { return i == 0 || tmp[i].u != tmp[i - 1].u; }));
    const size_t nb = boundaries.size();
    parlay::parallel_for(0, nb, [&](size_t bi) {
      const size_t l = boundaries[bi];
      const size_t r = (bi + 1 < nb) ? boundaries[bi + 1] : m_;
      counts[tmp[l].u] = r - l;
    });
    boundaries = parlay::sequence<size_t>();

    auto scan_res = parlay::scan(counts);
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t u) {
      raw_offsets_[u] = scan_res.first[u];
    });
    raw_offsets_[n_] = scan_res.second;
    counts = parlay::sequence<size_t>();

    raw_edges_ = parlay::sequence<RawEdge>::uninitialized(m_);
    parlay::parallel_for(0, m_, [&](size_t i) {
      raw_edges_[i] = RawEdge{tmp[i].v, tmp[i].st, tmp[i].ed};
    });
    tmp = parlay::sequence<UEdge>();

    // Sort each vertex's adjacency list by `st` (two-level parallel).
    parlay::parallel_for(
        0, static_cast<size_t>(n_),
        [&](size_t u) {
          const size_t l = raw_offsets_[u];
          const size_t r = raw_offsets_[u + 1];
          const size_t deg = r - l;
          if (deg <= 1) return;
          if (deg >= kBuildParThreshold) {
            parlay::integer_sort_inplace(
                parlay::make_slice(raw_edges_.data() + l, raw_edges_.data() + r),
                [](const RawEdge& e) -> uint32_t { return e.st; });
          } else {
            std::sort(raw_edges_.data() + l, raw_edges_.data() + r,
                      [](const RawEdge& a, const RawEdge& b) { return a.st < b.st; });
          }
        },
        64);

    // Phase 2: Build compact subtrees ONLY for hubs with deg > kTreeThreshold.
    auto tree_verts = parlay::filter(parlay::iota<uintV>(n_), [&](uintV u) {
      return raw_offsets_[u + 1] - raw_offsets_[u] > kTreeThreshold;
    });
    const size_t nt = tree_verts.size();
    if (nt == 0) return;

    auto subtrees = parlay::sequence<SubTree>(nt);
    parlay::parallel_for(
        0, nt,
        [&](size_t ti) {
          const uintV u = tree_verts[ti];
          const size_t l = raw_offsets_[u];
          const size_t deg = raw_offsets_[u + 1] - l;
          subtrees[ti] = build_par_rec(raw_edges_.data() + l, deg);
        },
        1);

    // Phase 3: Prefix sums + parallel pack into 4 global flat arrays.
    auto node_cnts = parlay::tabulate(nt, [&](size_t i) { return subtrees[i].nodes.size(); });
    auto cross_cnts = parlay::tabulate(nt, [&](size_t i) { return subtrees[i].start_edges.size(); });
    auto leaf_cnts = parlay::tabulate(nt, [&](size_t i) { return subtrees[i].leaf_edges.size(); });

    auto [node_offs, tot_nodes] = parlay::scan(node_cnts);
    auto [cross_offs, tot_cross] = parlay::scan(cross_cnts);
    auto [leaf_offs, tot_leaf] = parlay::scan(leaf_cnts);

    nodes_ = parlay::sequence<FlatNode>::uninitialized(tot_nodes);
    start_edges_ = parlay::sequence<KeyedEdge>::uninitialized(tot_cross);
    end_edges_ = parlay::sequence<KeyedEdge>::uninitialized(tot_cross);
    leaf_edges_ = parlay::sequence<RawEdge>::uninitialized(tot_leaf);

    parlay::parallel_for(
        0, nt,
        [&](size_t ti) {
          const uintV u = tree_verts[ti];
          const int32_t n_shift = static_cast<int32_t>(node_offs[ti]);
          const uint64_t c_shift = cross_offs[ti];
          const uint64_t l_shift = leaf_offs[ti];
          root_id_[u] = n_shift;

          const SubTree& st = subtrees[ti];
          const size_t nn = st.nodes.size();
          for (size_t j = 0; j < nn; ++j) {
            FlatNode nd = st.nodes[j];
            if (nd.is_leaf()) {
              nd.off += l_shift;
            } else {
              nd.off += c_shift;
              if (nd.left >= 0) nd.left += n_shift;
              if (nd.right >= 0) nd.right += n_shift;
            }
            nodes_[n_shift + j] = nd;
          }

          const size_t nc = st.start_edges.size();
          if (nc >= kBuildParThreshold) {
            parlay::parallel_for(0, nc, [&](size_t j) {
              start_edges_[c_shift + j] = st.start_edges[j];
              end_edges_[c_shift + j] = st.end_edges[j];
            });
          } else if (nc > 0) {
            std::copy(st.start_edges.begin(), st.start_edges.end(), start_edges_.data() + c_shift);
            std::copy(st.end_edges.begin(), st.end_edges.end(), end_edges_.data() + c_shift);
          }

          const size_t nl = st.leaf_edges.size();
          if (nl >= kBuildParThreshold) {
            parlay::parallel_for(0, nl, [&](size_t j) {
              leaf_edges_[l_shift + j] = st.leaf_edges[j];
            });
          } else if (nl > 0) {
            std::copy(st.leaf_edges.begin(), st.leaf_edges.end(), leaf_edges_.data() + l_shift);
          }
        },
        1);
  }

  // Auxiliary interval-tree index size in bytes (excluding raw CSR storage).
  size_t index_size_bytes() const {
    return root_id_.size() * sizeof(int32_t)
         + nodes_.size() * sizeof(FlatNode)
         + start_edges_.size() * sizeof(KeyedEdge)
         + end_edges_.size() * sizeof(KeyedEdge)
         + leaf_edges_.size() * sizeof(RawEdge);
  }

  size_t num_tree_vertices() const {
    return parlay::count_if(root_id_, [](int32_t r) { return r >= 0; });
  }

  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover, PredicateKind::kCustom};
  }

  parlay::sequence<Edge> get_edges(uintV u) const {
    const size_t l = raw_offsets_[u], r = raw_offsets_[u + 1];
    return parlay::tabulate(r - l, [&](size_t i) {
      return make_raw_edge(u, raw_edges_[l + i]);
    });
  }

  template <typename Visitor>
  inline void parallel_for_each_raw_edge_indexed(
      uintV u, size_t grain_size, Visitor&& vis) const {
    const size_t l = raw_offsets_[u];
    const size_t d = raw_offsets_[u + 1] - l;
    const RawEdge* base = raw_edges_.data() + l;
    if (d > grain_size) {
      parlay::parallel_for(0, d, [&](size_t j) {
        vis(j, make_raw_edge(u, base[j]));
      });
    } else {
      for (size_t j = 0; j < d; ++j) {
        vis(j, make_raw_edge(u, base[j]));
      }
    }
  }

  template <typename Visitor>
  inline void for_each_cover(uintV u, uintT t, Visitor&& vis) const {
    const int32_t rid = root_id_[u];
    if (rid >= 0) {
      stab_seq(u, rid, t, std::forward<Visitor>(vis));
    } else {
      const size_t l = raw_offsets_[u];
      const size_t r = raw_offsets_[u + 1];
      const RawEdge* base = raw_edges_.data();
      for (size_t i = l; i < r; ++i) {
        const RawEdge& e = base[i];
        if (e.st > t) break;
        if (t <= e.ed) vis(make_raw_edge(u, e));
      }
    }
  }

  template <typename Visitor>
  inline void for_each_cover_parallel(uintV u, uintT t, Visitor&& vis) const {
    const int32_t rid = root_id_[u];
    if (rid >= 0) {
      const size_t deg = raw_offsets_[u + 1] - raw_offsets_[u];
      if (deg >= kParallelThreshold) {
        auto vis_fn = std::forward<Visitor>(vis);
        stab_parallel(u, rid, t, vis_fn);
      } else {
        stab_seq(u, rid, t, std::forward<Visitor>(vis));
      }
      return;
    }
    const size_t l = raw_offsets_[u];
    const size_t r = raw_offsets_[u + 1];
    const RawEdge* base = raw_edges_.data();
    for (size_t i = l; i < r; ++i) {
      const RawEdge& e = base[i];
      if (e.st > t) break;
      if (t <= e.ed) vis(make_raw_edge(u, e));
    }
  }

  template <typename Visitor>
  inline void for_each_overlap(uintV u, uintT qs, uintT qe, Visitor&& vis) const {
    if (qs > qe) std::swap(qs, qe);
    const int32_t rid = root_id_[u];
    if (rid >= 0) {
      auto vis_fn = std::forward<Visitor>(vis);
      overlap_rec(u, rid, qs, qe, vis_fn);
    } else {
      const size_t l = raw_offsets_[u];
      const size_t r = raw_offsets_[u + 1];
      const RawEdge* base = raw_edges_.data();
      for (size_t i = l; i < r; ++i) {
        const RawEdge& e = base[i];
        if (e.st > qe) break;
        if (e.ed >= qs) vis(make_raw_edge(u, e));
      }
    }
  }

  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return out_degree(u);
    if (predicates.size() == 1 && predicates[0].kind() == PredicateKind::kCover) {
      const uintT t = static_cast<uintT>(predicates[0].ts());
      const int32_t rid = root_id_[u];
      if (rid >= 0) return count_cover_tree(rid, t);
      const size_t l = raw_offsets_[u];
      const size_t r = raw_offsets_[u + 1];
      const RawEdge* base = raw_edges_.data();
      size_t cnt = 0;
      for (size_t i = l; i < r; ++i) {
        if (base[i].st > t) break;
        if (t <= base[i].ed) ++cnt;
      }
      return cnt;
    }
    size_t cnt = 0;
    for_each(u, predicates, [&](const Edge&) { ++cnt; });
    return cnt;
  }

  parlay::sequence<Edge> query(uintV u, const std::vector<Predicate>& predicates) const {
    parlay::sequence<Edge> out;
    if (predicates.size() == 1 && predicates[0].kind() == PredicateKind::kCover) {
      const uintT t = static_cast<uintT>(predicates[0].ts());
      const int32_t rid = root_id_[u];
      if (rid >= 0) {
        stab_seq(u, rid, t, [&](const Edge& e) { out.push_back(e); });
      } else {
        const size_t l = raw_offsets_[u];
        const size_t r = raw_offsets_[u + 1];
        const RawEdge* base = raw_edges_.data();
        for (size_t i = l; i < r; ++i) {
          const RawEdge& e = base[i];
          if (e.st > t) break;
          if (t <= e.ed) out.push_back(make_raw_edge(u, e));
        }
      }
      return out;
    }
    for_each(u, predicates, [&](const Edge& e) { out.push_back(e); });
    return out;
  }

  template <typename Visitor>
  inline void for_each(uintV u, const std::vector<Predicate>& predicates,
                       Visitor&& vis) const {
    if (predicates.empty()) {
      const size_t l = raw_offsets_[u], r = raw_offsets_[u + 1];
      for (size_t i = l; i < r; ++i) vis(make_raw_edge(u, raw_edges_[i]));
      return;
    }
    if (predicates.size() == 1 && predicates[0].kind() == PredicateKind::kCover) {
      for_each_cover(u, static_cast<uintT>(predicates[0].ts()),
                     std::forward<Visitor>(vis));
      return;
    }
    // General multi-predicate / custom fallback on flat CSR (exact st & ed).
    const size_t l = raw_offsets_[u], r = raw_offsets_[u + 1];
    const RawEdge* base = raw_edges_.data();
    for (size_t i = l; i < r; ++i) {
      Edge e = make_raw_edge(u, base[i]);
      if (MatchAllPredicates(predicates, e)) vis(e);
    }
  }

  template <typename Visitor>
  inline void for_each_parallel(uintV u, const std::vector<Predicate>& predicates,
                                Visitor&& vis) const {
    if (predicates.size() == 1 && predicates[0].kind() == PredicateKind::kCover) {
      for_each_cover_parallel(u, static_cast<uintT>(predicates[0].ts()),
                              std::forward<Visitor>(vis));
      return;
    }
    for_each(u, predicates, std::forward<Visitor>(vis));
  }

  // Parallel Cover(t) snapshot extraction directly into CSR arrays.
  void extract_cover_fast(uintT t, parlay::sequence<size_t>& offsets,
                          parlay::sequence<uintV>& edges_out) const {
    const size_t n = n_;
    auto degs = parlay::sequence<size_t>::uninitialized(n);
    parlay::parallel_for(
        0, n,
        [&](size_t uu) {
          const uintV u = static_cast<uintV>(uu);
          const int32_t rid = root_id_[u];
          if (rid >= 0) {
            degs[uu] = count_cover_tree(rid, t);
          } else {
            const size_t l = raw_offsets_[u], r = raw_offsets_[u + 1];
            const RawEdge* base = raw_edges_.data();
            size_t c = 0;
            for (size_t i = l; i < r; ++i) {
              if (base[i].st > t) break;
              if (t <= base[i].ed) ++c;
            }
            degs[uu] = c;
          }
        },
        64);
    auto [prefix, total] = parlay::scan(degs);
    offsets = parlay::sequence<size_t>::uninitialized(n + 1);
    parlay::parallel_for(0, n, [&](size_t u) { offsets[u] = prefix[u]; });
    offsets[n] = total;

    edges_out = parlay::sequence<uintV>::uninitialized(total);
    parlay::parallel_for(
        0, n,
        [&](size_t uu) {
          const uintV u = static_cast<uintV>(uu);
          size_t pos = offsets[uu];
          if (pos == offsets[uu + 1]) return;
          for_each_cover(u, t, [&](const Edge& e) { edges_out[pos++] = e.v; });
        },
        64);
  }

  void ReadFromPbbsFile(const std::string& filename) {
    std::ifstream ifs(filename);
    if (!ifs) {
      throw std::runtime_error(
          "OptimizedIntervalTreeContainer::ReadFromPbbsFile: cannot open file");
    }

    parlay::sequence<Edge> edges;
    uintV u, v;
    uintT l, r;
    Weight w = default_weight();
    uintV maxv = 0;

    std::string line;
    while (std::getline(ifs, line)) {
      if (line.empty()) continue;
      std::stringstream ss(line);
      if (!(ss >> u >> v >> l >> r)) continue;
      if (!(ss >> w)) w = default_weight();
      edges.push_back(Edge{u, v, w, {l, r}});
      maxv = std::max(maxv, std::max(u, v));
    }

    n_ = edges.empty() ? 0 : (maxv + 1);
    init(edges);
  }

 private:
  uintV n_ = 0;
  size_t m_ = 0;
  parlay::sequence<size_t> raw_offsets_;
  parlay::sequence<RawEdge> raw_edges_;
  parlay::sequence<int32_t> root_id_;
  parlay::sequence<FlatNode> nodes_;
  parlay::sequence<KeyedEdge> start_edges_;
  parlay::sequence<KeyedEdge> end_edges_;
  parlay::sequence<RawEdge> leaf_edges_;
};

#endif  // OPTIMIZED_INTERVAL_TREE_H_
