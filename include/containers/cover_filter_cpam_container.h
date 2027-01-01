#ifndef COVER_FILTER_CPAM_CONTAINER_H_
#define COVER_FILTER_CPAM_CONTAINER_H_

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cpam/cpam.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "parlay/slice.h"
#include "predicate.h"
#include "temporal_edge.h"
#include "types.h"

// Cover-and-Filter persistent nested-CPAM container for interval temporal
// graphs (ParTG-CPAM, Section 4.2.2 and Appendix B of the ParTG paper).
//
// Adapted from FlashbackANN's cover-and-filter checkpointing:
//   1. Two-level persistent CPAM tree:
//        OuterMap (block size OB=16): active vertex u -> InnerMap
//        InnerMap (block size IB=64): sorted local edge IDs into adj_[u]
//   2. Cover-and-Filter window partitioning:
//      All 2m endpoint events (insert at l_e, delete at r_e + 1) are sorted by
//      timestamp and greedily packed into contiguous windows W_i = [f_i, l_i]
//      of at most W events without splitting same-timestamp groups (any single
//      timestamp with > W events forms an exact singleton window, is_exact=true).
//      By default (W == 0), W is chosen adaptively from target checkpoint count
//      K = 32 as W = max(min_W, ceil(total_events / K)), creating at most 2K
//      checkpoints across all graph scales.
//   3. Zero-replay, read-only Cover(t) queries:
//      Checkpoint R_i stores the exact covering superset
//          R_i = { e in E | l_e <= l_i && r_e >= f_i }
//      (insertions applied through l_i; deletions applied through l_{i-1}).
//      Every Cover(t) query with t in [f_i, f_{i+1}) has ZERO false negatives
//      and at most W false positives across the whole graph, with ZERO replay
//      and ZERO tree mutation at query time.
//   4. Engineering optimizations (Appendix B):
//      - Fused disjoint batch updates: transitioning R_{i-1} -> R_i merges
//        deferred deletions from W_{i-1}'s (f_{i-1}, l_{i-1}], pre-deletions
//        at f_i, and insertions in W_i into ONE disjoint parallel batch update.
//      - Single-pass CSR extraction: each non-exact window stores a compact
//        sorted dirty_edges list of edges modified in (f_i, l_i] (O(m) total
//        space across all windows). extract_cover_dense computes exact CSR
//        offsets in O(n + W) from outer-map sizes minus invalid dirty edges,
//        then traverses each inner tree once with zero lifespan checks on
//        unaffected vertices.

namespace cf_cpam_detail {
// Lock-free sparse pointer bitmap used by index_size_bytes() to count shared
// path-copied CPAM tree nodes across checkpoints exactly once.
class ConcurrentPointerBitmap {
  static constexpr std::size_t kFanout = 1024;
  static constexpr unsigned kChunkShift = 18;  // 256 KiB address coverage

  struct Table {
    std::atomic<void*> child[kFanout];
    Table() {
      for (auto& x : child) x.store(nullptr, std::memory_order_relaxed);
    }
  };

  struct alignas(64) BitmapPage {
    std::atomic<std::uint64_t> bits[512];  // 512 * 64 = 32768 slots
    BitmapPage() {
      for (auto& x : bits) x.store(0, std::memory_order_relaxed);
    }
  };

  Table root_;

  static Table* ensure_table(std::atomic<void*>& slot) {
    void* p = slot.load(std::memory_order_acquire);
    if (!p) {
      Table* fresh = new Table();
      void* expected = nullptr;
      if (slot.compare_exchange_strong(expected, fresh,
                                       std::memory_order_release,
                                       std::memory_order_acquire)) {
        p = fresh;
      } else {
        delete fresh;
        p = expected;
      }
    }
    return static_cast<Table*>(p);
  }

  static BitmapPage* ensure_page(std::atomic<void*>& slot) {
    void* p = slot.load(std::memory_order_acquire);
    if (!p) {
      BitmapPage* fresh = new BitmapPage();
      void* expected = nullptr;
      if (slot.compare_exchange_strong(expected, fresh,
                                       std::memory_order_release,
                                       std::memory_order_acquire)) {
        p = fresh;
      } else {
        delete fresh;
        p = expected;
      }
    }
    return static_cast<BitmapPage*>(p);
  }

  static void destroy_children(Table* table, int level) {
    for (auto& slot : table->child) {
      void* p = slot.load(std::memory_order_relaxed);
      if (!p) continue;
      if (level == 0) {
        delete static_cast<BitmapPage*>(p);
      } else {
        auto* subtree = static_cast<Table*>(p);
        destroy_children(subtree, level - 1);
        delete subtree;
      }
    }
  }

 public:
  ConcurrentPointerBitmap() = default;
  ConcurrentPointerBitmap(const ConcurrentPointerBitmap&) = delete;
  ConcurrentPointerBitmap& operator=(const ConcurrentPointerBitmap&) = delete;
  ~ConcurrentPointerBitmap() { destroy_children(&root_, 4); }

  bool mark_first(const void* ptr) {
    const auto address = reinterpret_cast<std::uintptr_t>(ptr);
    assert(ptr != nullptr && (address & 7) == 0);
    const std::uintptr_t chunk = address >> kChunkShift;
    Table* table = &root_;
    for (int level = 4; level > 0; --level) {
      const std::size_t i = (chunk >> (10 * level)) & 1023ULL;
      table = ensure_table(table->child[i]);
    }
    auto* page = ensure_page(table->child[chunk & 1023ULL]);
    const std::size_t slot = (address & ((1ULL << kChunkShift) - 1)) >> 3;
    const std::uint64_t mask = 1ULL << (slot & 63);
    const auto previous =
        page->bits[slot >> 6].fetch_or(mask, std::memory_order_relaxed);
    return (previous & mask) == 0;
  }
};
}  // namespace cf_cpam_detail

// Global defaults consumed by CoverFilterCPAMContainer's 1-argument constructor
// (used by TemporalGraph<Weight, TimeInterval, CoverFilterCPAMContainer<...>>).
// When W == 0 (default), window size is selected adaptively from target_k:
//   W = max(min_W, ceil(total_events / target_k)).
struct CFCPAMDefaults {
  inline static size_t W = 0;            // 0 => adaptive from target_k
  inline static size_t target_k = 32;    // Paper default K = 32
  inline static size_t min_W = 131072;   // Floor on adaptive W for small graphs
  inline static bool store_dirty = true; // Single-pass CSR extraction lists
  inline static bool verbose = false;
  inline static size_t last_num_blocks = 0;
  inline static size_t last_exact_blocks = 0;
  inline static size_t last_effective_W = 0;
};

template <typename WeightType, typename TemporalType = TimeInterval,
          size_t InnerBlockSize = 64, size_t OuterBlockSize = 16>
class CoverFilterCPAMContainer {
 public:
  static_assert(std::is_same_v<TemporalType, TimeInterval>,
                "CoverFilterCPAMContainer is specialized for TimeInterval graphs.");
  using Edge = TemporalEdge<WeightType, TemporalType>;
  using Predicate = TemporalPredicate<TemporalType, Edge>;
  using PredicateKind = typename Predicate::Kind;
  using EdgeKey = std::uint32_t;

 private:
  struct InnerEntry {
    using key_t = EdgeKey;
    static inline bool comp(const key_t& a, const key_t& b) { return a < b; }
  };
  using InnerMap = cpam::pam_set<InnerEntry, InnerBlockSize>;

  struct OuterEntry {
    using key_t = uintV;
    using val_t = InnerMap;
    static inline bool comp(const key_t& a, const key_t& b) { return a < b; }
  };
  using OuterMap = cpam::pam_map<OuterEntry, OuterBlockSize>;

  struct Event {
    uintT time;
    uintV u;
    EdgeKey edge_id;
    bool insert;
  };

  struct DirtyEdge {
    uintV u;
    EdgeKey edge_id;
  };

  struct Block {
    uintT first_time;
    uintT last_time;
    bool is_exact;
    OuterMap checkpoint;
    // Sorted unique (u, edge_id) for events strictly in (first_time, last_time].
    // Empty when is_exact == true or store_dirty_edges_ == false.
    parlay::sequence<DirtyEdge> dirty_edges;
    // Distinct dirty vertices and their slice offsets into dirty_edges.
    parlay::sequence<uintV> dirty_verts;
    parlay::sequence<std::uint32_t> dirty_offsets;

    Block(uintT first, uintT last, bool exact, const OuterMap& root,
          parlay::sequence<DirtyEdge>&& de,
          parlay::sequence<uintV>&& dv,
          parlay::sequence<std::uint32_t>&& doff)
        : first_time(first),
          last_time(last),
          is_exact(exact),
          checkpoint(root),
          dirty_edges(std::move(de)),
          dirty_verts(std::move(dv)),
          dirty_offsets(std::move(doff)) {}
  };

  struct RowUpdate {
    uintV u = 0;
    bool existed = false;
    InnerMap inner;
  };

 public:
  // If target_updates_per_block == 0 (default), adaptive window sizing uses
  // W = max(min_updates_per_block, ceil(total_events / target_k)).
  explicit CoverFilterCPAMContainer(
      uintV n,
      size_t target_updates_per_block = CFCPAMDefaults::W,
      bool store_dirty_edges = CFCPAMDefaults::store_dirty,
      bool verbose = CFCPAMDefaults::verbose,
      size_t target_k = CFCPAMDefaults::target_k,
      size_t min_updates_per_block = CFCPAMDefaults::min_W)
      : n_(n),
        m_(0),
        adj_(n),
        target_updates_per_block_(target_updates_per_block),
        effective_updates_per_block_(target_updates_per_block),
        target_k_(target_k),
        min_updates_per_block_(min_updates_per_block),
        store_dirty_edges_(store_dirty_edges),
        verbose_(verbose) {
    if (target_updates_per_block_ == 0 && target_k_ == 0) {
      throw std::invalid_argument(
          "CoverFilterCPAMContainer: either fixed W or target_k must be positive");
    }
  }

  void Init(const parlay::sequence<Edge>& edge_set) { init(edge_set); }

  void init(const parlay::sequence<Edge>& edge_set) {
    using Clock = std::chrono::steady_clock;
    const auto init_begin = Clock::now();
    auto seconds_since = [](const auto& begin) {
      return std::chrono::duration<double>(Clock::now() - begin).count();
    };
    m_ = edge_set.size();
    if (verbose_) {
      std::cerr << "[cf_cpam_build] begin n=" << n_
                << " intervals=" << m_
                << " fixed_W=" << target_updates_per_block_
                << " target_K=" << target_k_
                << " IB=" << InnerBlockSize
                << " OB=" << OuterBlockSize
                << " dirty_list=" << store_dirty_edges_
                << std::endl;
    }

    // 1. Group immutable temporal edges by source vertex u (parallel).
    auto phase = Clock::now();
    std::atomic<bool> bad_u(false);
    parlay::sequence<Edge> all = edge_set;
    parlay::parallel_for(0, all.size(), [&](size_t i) {
      if (all[i].u >= n_) bad_u.store(true, std::memory_order_relaxed);
    });
    if (bad_u.load(std::memory_order_relaxed)) {
      throw std::runtime_error("CoverFilterCPAMContainer: edge source id exceeds n");
    }
    parlay::integer_sort_inplace(all, [](const Edge& e) { return e.u; });

    // Parallel CSR boundary detection for sorted all[].u.
    parlay::sequence<size_t> start(static_cast<size_t>(n_) + 1, all.size());
    if (!all.empty()) {
      start[0] = 0;
      parlay::parallel_for(0, all.size(), [&](size_t i) {
        if (i == 0) {
          for (uintV u = 0; u <= all[0].u; ++u) start[u] = 0;
        } else if (all[i].u != all[i - 1].u) {
          for (uintV u = all[i - 1].u + 1; u <= all[i].u; ++u) start[u] = i;
        }
      });
    } else {
      parlay::parallel_for(0, static_cast<size_t>(n_) + 1, [&](size_t i) {
        start[i] = 0;
      });
    }

    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);
    constexpr size_t kParallelCopyThreshold = 2048;
    constexpr size_t kCopyGrain = 1000;
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      const size_t l = start[uu];
      const size_t r = start[uu + 1];
      const size_t d = r - l;
      if (d == 0) return;
      adj_[uu] = parlay::sequence<Edge>(d);
      if (d >= kParallelCopyThreshold) {
        parlay::parallel_for(
            0, d, [&](size_t j) { adj_[uu][j] = all[l + j]; }, kCopyGrain);
        parlay::sort_inplace(adj_[uu], [](const Edge& a, const Edge& b) {
          if (a.v != b.v) return a.v < b.v;
          if (a.temporal_info.first != b.temporal_info.first)
            return a.temporal_info.first < b.temporal_info.first;
          return a.temporal_info.second < b.temporal_info.second;
        });
      } else {
        std::copy(all.begin() + l, all.begin() + r, adj_[uu].begin());
        std::sort(adj_[uu].begin(), adj_[uu].end(),
                  [](const Edge& a, const Edge& b) {
                    if (a.v != b.v) return a.v < b.v;
                    if (a.temporal_info.first != b.temporal_info.first)
                      return a.temporal_info.first < b.temporal_info.first;
                    return a.temporal_info.second < b.temporal_info.second;
                  });
      }
    });
    all = parlay::sequence<Edge>();
    start = parlay::sequence<size_t>();
    if (verbose_) {
      std::cerr << "[cf_cpam_build] phase=build_adj done_s="
                << seconds_since(phase) << std::endl;
    }

    BuildCoverFilterIndex();
    if (verbose_) {
      std::cerr << "[cf_cpam_build] done total_s=" << seconds_since(init_begin)
                << " W=" << effective_updates_per_block_
                << " blocks=" << blocks_.size() << std::endl;
    }
  }

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }
  size_t out_degree(uintV u) const { return adj_[u].size(); }
  const parlay::sequence<Edge>& get_edges_ref(uintV u) const { return adj_[u]; }
  parlay::sequence<Edge> get_edges(uintV u) const { return adj_[u]; }
  size_t num_blocks() const { return blocks_.size(); }
  size_t target_updates_per_block() const { return effective_updates_per_block_; }

  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover};
  }

  // -------------------- Query helpers --------------------

  // Returns index of block covering timestamp t, or -1 if t < blocks_[0].first_time.
  inline ssize_t FindBlock(uintT t) const {
    if (blocks_.empty() || t < blocks_.front().first_time) return -1;
    size_t lo = 0;
    size_t hi = blocks_.size();
    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if (blocks_[mid].first_time <= t) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return static_cast<ssize_t>(lo - 1);
  }

  size_t num_neighbors(uintV u,
                       const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return out_degree(u);
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr && predicates.size() == 1) {
      const uintT t = static_cast<uintT>(cover->ts());
      const ssize_t bi = FindBlock(t);
      if (bi < 0) return 0;
      const Block& blk = blocks_[static_cast<size_t>(bi)];
      auto inner = blk.checkpoint.find(u);
      if (!inner.has_value()) return 0;
      const size_t sz = inner->size();
      if (blk.is_exact) return sz;
      if (store_dirty_edges_) {
        // Binary search u in blk.dirty_verts (O(log W)) and subtract invalid dirty edges.
        const auto it = std::lower_bound(blk.dirty_verts.begin(),
                                         blk.dirty_verts.end(), u);
        if (it == blk.dirty_verts.end() || *it != u) return sz;
        const size_t idx = static_cast<size_t>(it - blk.dirty_verts.begin());
        const size_t l = blk.dirty_offsets[idx];
        const size_t r = blk.dirty_offsets[idx + 1];
        const auto& raw = adj_[u];
        size_t invalid = 0;
        for (size_t i = l; i < r; ++i) {
          const auto& ti = raw[blk.dirty_edges[i].edge_id].temporal_info;
          if (t < ti.first || t > ti.second) ++invalid;
        }
        return sz - invalid;
      }
      // No dirty list: scan inner and count valid.
      const auto& raw = adj_[u];
      size_t cnt = 0;
      InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
        const auto& ti = raw[static_cast<size_t>(edge_id)].temporal_info;
        if (ti.first <= t && t <= ti.second) ++cnt;
      });
      return cnt;
    }
    return query(u, predicates).size();
  }

  parlay::sequence<Edge> query(
      uintV u, const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return get_edges(u);
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr) {
      const uintT t = static_cast<uintT>(cover->ts());
      const ssize_t bi = FindBlock(t);
      if (bi < 0) return {};
      const Block& blk = blocks_[static_cast<size_t>(bi)];
      auto inner = blk.checkpoint.find(u);
      if (!inner.has_value()) return {};
      const auto& raw = adj_[u];
      parlay::sequence<Edge> out;
      out.reserve(inner->size());
      if (predicates.size() == 1 && blk.is_exact) {
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          out.push_back(raw[static_cast<size_t>(edge_id)]);
        });
      } else if (predicates.size() == 1) {
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
            out.push_back(e);
          }
        });
      } else {
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (MatchAllPredicates(predicates, e)) out.push_back(e);
        });
      }
      return out;
    }
    return parlay::filter(adj_[u], [&](const Edge& e) {
      return MatchAllPredicates(predicates, e);
    });
  }

  template <class Visitor>
  void for_each_cover(uintV u, uintT t, Visitor&& vis) const {
    const ssize_t bi = FindBlock(t);
    if (bi < 0) return;
    const Block& blk = blocks_[static_cast<size_t>(bi)];
    auto inner = blk.checkpoint.find(u);
    if (!inner.has_value()) return;
    const Edge* const raw = adj_[u].data();
    if (blk.is_exact) {
      InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
        vis(raw[static_cast<size_t>(edge_id)]);
      });
    } else {
      InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
        const Edge& e = raw[static_cast<size_t>(edge_id)];
        if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
          vis(e);
        }
      });
    }
  }

  template <class Visitor>
  void for_each_cover_parallel(uintV u, uintT t, Visitor&& vis) const {
    const ssize_t bi = FindBlock(t);
    if (bi < 0) return;
    const Block& blk = blocks_[static_cast<size_t>(bi)];
    auto inner = blk.checkpoint.find(u);
    if (!inner.has_value()) return;
    const Edge* const raw = adj_[u].data();
    constexpr size_t kParallelThreshold = 2048;
    if (blk.is_exact) {
      if (inner->size() < kParallelThreshold) {
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          vis(raw[static_cast<size_t>(edge_id)]);
        });
      } else {
        InnerMap::foreach_index(*inner, [&](const auto& edge_id, size_t /*i*/) {
          vis(raw[static_cast<size_t>(edge_id)]);
        });
      }
    } else {
      if (inner->size() < kParallelThreshold) {
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
            vis(e);
          }
        });
      } else {
        InnerMap::foreach_index(*inner, [&](const auto& edge_id, size_t /*i*/) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
            vis(e);
          }
        });
      }
    }
  }

  template <class Visitor>
  void for_each(uintV u, const std::vector<Predicate>& predicates,
                Visitor&& vis) const {
    if (predicates.empty()) {
      for (const auto& e : adj_[u]) vis(e);
      return;
    }
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr) {
      const uintT t = static_cast<uintT>(cover->ts());
      if (predicates.size() == 1) {
        for_each_cover(u, t, std::forward<Visitor>(vis));
      } else {
        const ssize_t bi = FindBlock(t);
        if (bi < 0) return;
        const Block& blk = blocks_[static_cast<size_t>(bi)];
        auto inner = blk.checkpoint.find(u);
        if (!inner.has_value()) return;
        const Edge* const raw = adj_[u].data();
        InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (MatchAllPredicates(predicates, e)) vis(e);
        });
      }
      return;
    }
    for (const auto& e : adj_[u]) {
      if (MatchAllPredicates(predicates, e)) vis(e);
    }
  }

  template <class Visitor>
  inline void for_each_parallel(uintV u,
                                const std::vector<Predicate>& predicates,
                                Visitor&& vis) const {
    if (!predicates.empty() && predicates.size() == 1 &&
        predicates[0].kind() == PredicateKind::kCover) {
      for_each_cover_parallel(u, static_cast<uintT>(predicates[0].ts()),
                              std::forward<Visitor>(vis));
      return;
    }
    for_each(u, predicates, std::forward<Visitor>(vis));
  }

  // -------------------- Full-graph snapshot extraction --------------------
  // Zero replay, zero CPAM mutations, 100% read-only & thread-safe.
  void extract_cover_dense(uintT t, parlay::sequence<size_t>& offsets,
                           parlay::sequence<uintV>& edges) const {
    const size_t nn = static_cast<size_t>(n_);
    const ssize_t bi = FindBlock(t);
    if (bi < 0) {
      offsets = parlay::sequence<size_t>(nn + 1, 0);
      edges = parlay::sequence<uintV>();
      return;
    }
    const Block& blk = blocks_[static_cast<size_t>(bi)];
    const OuterMap& cp = blk.checkpoint;
    offsets = parlay::sequence<size_t>(nn + 1, 0);

    constexpr size_t kFillParallelThreshold = 512;

    if (blk.is_exact) {
      // Exact snapshot: zero filtering needed in Pass 1 or Pass 2.
      OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
        offsets[static_cast<size_t>(std::get<0>(entry))] =
            std::get<1>(entry).size();
      });
      auto degree_slice = parlay::make_slice(offsets.begin(), offsets.begin() + nn);
      const size_t total_edges = parlay::scan_inplace(degree_slice);
      offsets[nn] = total_edges;
      edges = parlay::sequence<uintV>::uninitialized(total_edges);
      uintV* const out_edges = edges.data();

      OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
        const uintV u = std::get<0>(entry);
        const auto& inner = std::get<1>(entry);
        const Edge* const raw = adj_[u].data();
        uintV* const dst = out_edges + offsets[u];
        const size_t d = inner.size();
        if (d < kFillParallelThreshold) {
          size_t j = 0;
          InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
            dst[j++] = raw[static_cast<size_t>(edge_id)].v;
          });
        } else {
          InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
            dst[j] = raw[static_cast<size_t>(edge_id)].v;
          });
        }
      });
      return;
    }

    if (store_dirty_edges_) {
      // Fast single-pass-inner path:
      // Pass 1: O(n) read outer sizes, then O(W) subtract invalid dirty edges.
      OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
        offsets[static_cast<size_t>(std::get<0>(entry))] =
            std::get<1>(entry).size();
      });

      const size_t ndv = blk.dirty_verts.size();
      parlay::parallel_for(0, ndv, [&](size_t idx) {
        const uintV u = blk.dirty_verts[idx];
        const size_t l = blk.dirty_offsets[idx];
        const size_t r = blk.dirty_offsets[idx + 1];
        const Edge* const raw = adj_[u].data();
        size_t invalid = 0;
        for (size_t i = l; i < r; ++i) {
          const auto& ti = raw[blk.dirty_edges[i].edge_id].temporal_info;
          if (t < ti.first || t > ti.second) ++invalid;
        }
        if (invalid != 0) {
          offsets[u] -= invalid;
        }
      });

      auto degree_slice = parlay::make_slice(offsets.begin(), offsets.begin() + nn);
      const size_t total_edges = parlay::scan_inplace(degree_slice);
      offsets[nn] = total_edges;
      edges = parlay::sequence<uintV>::uninitialized(total_edges);
      uintV* const out_edges = edges.data();

      // Pass 2: Clean vertices (valid_d == d) copy directly without timestamp
      // checks; dirty vertices (valid_d < d) filter once.
      OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
        const uintV u = std::get<0>(entry);
        const auto& inner = std::get<1>(entry);
        const size_t d = inner.size();
        const size_t valid_d = offsets[u + 1] - offsets[u];
        if (valid_d == 0) return;
        const Edge* const raw = adj_[u].data();
        uintV* const dst = out_edges + offsets[u];
        if (valid_d == d) {
          if (d < kFillParallelThreshold) {
            size_t j = 0;
            InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
              dst[j++] = raw[static_cast<size_t>(edge_id)].v;
            });
          } else {
            InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
              dst[j] = raw[static_cast<size_t>(edge_id)].v;
            });
          }
        } else {
          if (d < 4096) {
            size_t j = 0;
            InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
              const Edge& e = raw[static_cast<size_t>(edge_id)];
              if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
                dst[j++] = e.v;
              }
            });
          } else {
            // Parallel pack for high-degree dirty hub.
            parlay::sequence<uintV> tmp = parlay::sequence<uintV>::uninitialized(d);
            parlay::sequence<std::uint8_t> keep =
                parlay::sequence<std::uint8_t>::uninitialized(d);
            InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
              const Edge& e = raw[static_cast<size_t>(edge_id)];
              tmp[j] = e.v;
              keep[j] = (e.temporal_info.first <= t && t <= e.temporal_info.second)
                            ? 1
                            : 0;
            });
            auto packed = parlay::pack(tmp, keep);
            parlay::parallel_for(0, packed.size(), [&](size_t j) {
              dst[j] = packed[j];
            });
          }
        }
      });
      return;
    }

    // Fallback when store_dirty_edges_ == false: zero extra storage, 2-pass filter.
    OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
      const uintV u = std::get<0>(entry);
      const auto& inner = std::get<1>(entry);
      const Edge* const raw = adj_[u].data();
      size_t cnt = 0;
      if (inner.size() < 4096) {
        InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
          const auto& ti = raw[static_cast<size_t>(edge_id)].temporal_info;
          if (ti.first <= t && t <= ti.second) ++cnt;
        });
      } else {
        parlay::sequence<size_t> flags(inner.size());
        InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
          const auto& ti = raw[static_cast<size_t>(edge_id)].temporal_info;
          flags[j] = (ti.first <= t && t <= ti.second) ? 1 : 0;
        });
        cnt = parlay::reduce(flags);
      }
      offsets[u] = cnt;
    });
    auto degree_slice = parlay::make_slice(offsets.begin(), offsets.begin() + nn);
    const size_t total_edges = parlay::scan_inplace(degree_slice);
    offsets[nn] = total_edges;
    edges = parlay::sequence<uintV>::uninitialized(total_edges);
    uintV* const out_edges = edges.data();

    OuterMap::foreach_index(cp, [&](const auto& entry, size_t /*i*/) {
      const uintV u = std::get<0>(entry);
      const auto& inner = std::get<1>(entry);
      const size_t valid_d = offsets[u + 1] - offsets[u];
      if (valid_d == 0) return;
      const Edge* const raw = adj_[u].data();
      uintV* const dst = out_edges + offsets[u];
      const size_t d = inner.size();
      if (valid_d == d) {
        if (d < kFillParallelThreshold) {
          size_t j = 0;
          InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
            dst[j++] = raw[static_cast<size_t>(edge_id)].v;
          });
        } else {
          InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
            dst[j] = raw[static_cast<size_t>(edge_id)].v;
          });
        }
      } else if (d < 4096) {
        size_t j = 0;
        InnerMap::foreach_seq(inner, [&](const auto& edge_id) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          if (e.temporal_info.first <= t && t <= e.temporal_info.second) {
            dst[j++] = e.v;
          }
        });
      } else {
        parlay::sequence<uintV> tmp = parlay::sequence<uintV>::uninitialized(d);
        parlay::sequence<std::uint8_t> keep =
            parlay::sequence<std::uint8_t>::uninitialized(d);
        InnerMap::foreach_index(inner, [&](const auto& edge_id, size_t j) {
          const Edge& e = raw[static_cast<size_t>(edge_id)];
          tmp[j] = e.v;
          keep[j] = (e.temporal_info.first <= t && t <= e.temporal_info.second)
                        ? 1
                        : 0;
        });
        auto packed = parlay::pack(tmp, keep);
        parlay::parallel_for(0, packed.size(), [&](size_t j) {
          dst[j] = packed[j];
        });
      }
    });
  }

  // Exact retained CPAM index size in bytes (excluding adj_), deduplicating
  // path-copied shared nodes across checkpoints via ConcurrentPointerBitmap.
  size_t index_size_bytes() const {
    using OuterTree = typename OuterMap::Tree;
    using InnerTree = typename InnerMap::Tree;

    cf_cpam_detail::ConcurrentPointerBitmap seen;

    auto visit_inner = [&](auto&& self, typename InnerMap::node* p) -> size_t {
      if (!p || !seen.mark_first(p)) return 0;
      if (InnerTree::is_compressed(p)) {
        return InnerTree::cast_to_compressed(p)->size_in_bytes;
      }
      auto* r = InnerTree::cast_to_regular(p);
      return sizeof(typename InnerTree::regular_node)
           + self(self, r->lc) + self(self, r->rc);
    };

    auto visit_outer = [&](auto&& self, typename OuterMap::node* p) -> size_t {
      if (!p || !seen.mark_first(p)) return 0;
      if (OuterTree::is_compressed(p)) {
        auto* c = OuterTree::cast_to_compressed(p);
        size_t sum = c->size_in_bytes;
        OuterTree::iterate_seq(p, [&](const auto& entry) {
          const auto& inner = std::get<1>(entry);
          sum += visit_inner(visit_inner, inner.root);
        });
        return sum;
      }
      auto* r = OuterTree::cast_to_regular(p);
      const auto& entry = OuterTree::get_entry(p);
      const auto& inner = std::get<1>(entry);
      size_t sum = sizeof(typename OuterTree::regular_node)
                 + visit_inner(visit_inner, inner.root);
      if (OuterTree::size(p) >= 32768) {
        size_t left = 0, right = 0;
        parlay::par_do(
            [&] { left = self(self, r->lc); },
            [&] { right = self(self, r->rc); });
        return sum + left + right;
      }
      return sum + self(self, r->lc) + self(self, r->rc);
    };

    parlay::sequence<size_t> checkpoint_bytes(blocks_.size(), 0);
    parlay::parallel_for(0, blocks_.size(), [&](size_t i) {
      checkpoint_bytes[i] = visit_outer(visit_outer, blocks_[i].checkpoint.root);
    }, 1);

    size_t bytes = blocks_.size() * sizeof(Block);
    for (size_t i = 0; i < blocks_.size(); ++i) {
      bytes += checkpoint_bytes[i];
      bytes += blocks_[i].dirty_edges.size() * sizeof(DirtyEdge);
      bytes += blocks_[i].dirty_verts.size() * sizeof(uintV);
      bytes += blocks_[i].dirty_offsets.size() * sizeof(std::uint32_t);
    }
    return bytes;
  }

 private:
  uintV n_ = 0;
  size_t m_ = 0;
  parlay::sequence<parlay::sequence<Edge>> adj_;
  std::vector<Block> blocks_;
  size_t target_updates_per_block_ = 0;      // 0 => adaptive from target_k_
  size_t effective_updates_per_block_ = 0;   // actual W used in latest init()
  size_t target_k_ = 32;
  size_t min_updates_per_block_ = 131072;
  bool store_dirty_edges_ = true;
  bool verbose_ = false;

  void BuildCoverFilterIndex() {
    using Clock = std::chrono::steady_clock;
    const auto build_begin = Clock::now();
    auto elapsed = [](const auto& begin) {
      return std::chrono::duration<double>(Clock::now() - begin).count();
    };
    blocks_.clear();
    if (m_ == 0) return;

    const uintT kMaxTime = std::numeric_limits<uintT>::max();
    const std::uint64_t max_local_edges =
        static_cast<std::uint64_t>(std::numeric_limits<EdgeKey>::max()) + 1ULL;

    // 1) Count endpoint events and validate input.
    auto phase = Clock::now();
    parlay::sequence<size_t> event_counts(static_cast<size_t>(n_), 0);
    std::atomic<bool> bad_interval(false);
    std::atomic<bool> degree_overflow(false);
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      const auto& row = adj_[uu];
      if (static_cast<std::uint64_t>(row.size()) > max_local_edges) {
        degree_overflow.store(true, std::memory_order_relaxed);
        return;
      }
      size_t count = row.size();
      for (const auto& e : row) {
        const uintT l = static_cast<uintT>(e.temporal_info.first);
        const uintT r = static_cast<uintT>(e.temporal_info.second);
        if (r < l) bad_interval.store(true, std::memory_order_relaxed);
        if (r != kMaxTime) ++count;
      }
      event_counts[uu] = count;
    });
    if (degree_overflow.load(std::memory_order_relaxed)) {
      throw std::runtime_error(
          "CoverFilterCPAMContainer: vertex degree exceeds 32-bit local edge-id");
    }
    if (bad_interval.load(std::memory_order_relaxed)) {
      throw std::runtime_error("CoverFilterCPAMContainer: interval edge has r < l");
    }
    auto event_scan = parlay::scan(event_counts);
    auto& event_offsets = event_scan.first;
    const size_t total_events = event_scan.second;

    effective_updates_per_block_ =
        (target_updates_per_block_ > 0)
            ? target_updates_per_block_
            : std::max<size_t>(
                  min_updates_per_block_,
                  (total_events + target_k_ - 1) / target_k_);
    const size_t W = effective_updates_per_block_;

    // 2) Materialize temporary endpoint events (freed after construction).
    parlay::sequence<Event> events =
        parlay::sequence<Event>::uninitialized(total_events);
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      const auto& row = adj_[uu];
      size_t w = event_offsets[uu];
      const uintV u = static_cast<uintV>(uu);
      for (size_t j = 0; j < row.size(); ++j) {
        const Edge& e = row[j];
        const uintT l = static_cast<uintT>(e.temporal_info.first);
        const uintT r = static_cast<uintT>(e.temporal_info.second);
        const EdgeKey id = static_cast<EdgeKey>(j);
        events[w++] = Event{l, u, id, true};
        if (r != kMaxTime) {
          events[w++] = Event{static_cast<uintT>(r + 1), u, id, false};
        }
      }
    });
    event_counts = parlay::sequence<size_t>();
    event_offsets = parlay::sequence<size_t>();

    // 3) Sort events by timestamp via parallel integer sort.
    phase = Clock::now();
    parlay::integer_sort_inplace(events, [](const Event& e) { return e.time; });
    if (verbose_) {
      std::cerr << "[cf_cpam_build] phase=sort_events done_s=" << elapsed(phase)
                << " total_events=" << total_events << " W=" << W << std::endl;
    }

    // 4) Identify timestamp group boundaries in parallel.
    phase = Clock::now();
    parlay::sequence<std::uint8_t> grp_flag =
        parlay::sequence<std::uint8_t>::uninitialized(total_events);
    parlay::parallel_for(0, total_events, [&](size_t i) {
      grp_flag[i] = (i == 0 || events[i].time != events[i - 1].time) ? 1 : 0;
    });
    auto grp_starts = parlay::pack_index<size_t>(grp_flag);
    grp_flag = parlay::sequence<std::uint8_t>();
    const size_t num_groups = grp_starts.size();

    // 5) Partition timestamp groups into Cover-and-Filter windows <= W.
    //    Single timestamp groups with size > W (or isolated 1-timestamp windows)
    //    become exact singleton windows (is_exact = true).
    struct WinSpec {
      size_t g_begin;       // inclusive group index
      size_t g_end;         // exclusive group index
      size_t ev_begin;      // events[ev_begin .. ev_end)
      size_t ev_first_end;  // end of first timestamp group in this window
      size_t ev_end;
      uintT first_time;
      uintT last_time;
      bool is_exact;
    };
    std::vector<WinSpec> windows;
    windows.reserve(total_events / W + 16);
    {
      size_t g = 0;
      while (g < num_groups) {
        const size_t g_start = g;
        const size_t ev_b = grp_starts[g];
        const size_t ev_first_e =
            (g + 1 < num_groups) ? grp_starts[g + 1] : total_events;
        size_t ev_e = ev_first_e;
        size_t w_cnt = ev_e - ev_b;
        ++g;
        if (w_cnt <= W) {
          while (g < num_groups) {
            const size_t next_e =
                (g + 1 < num_groups) ? grp_starts[g + 1] : total_events;
            const size_t next_sz = next_e - ev_e;
            if (w_cnt + next_sz > W) break;
            w_cnt += next_sz;
            ev_e = next_e;
            ++g;
          }
        }
        const bool exact = (g == g_start + 1);
        windows.push_back(WinSpec{
            g_start, g, ev_b, ev_first_e, ev_e,
            events[ev_b].time, events[ev_e - 1].time, exact});
      }
    }
    grp_starts = parlay::sequence<size_t>();
    blocks_.reserve(windows.size());
    if (verbose_) {
      size_t exact_cnt = 0;
      for (const auto& w : windows) exact_cnt += w.is_exact ? 1 : 0;
      std::cerr << "[cf_cpam_build] phase=partition done_s=" << elapsed(phase)
                << " windows=" << windows.size()
                << " exact_windows=" << exact_cnt
                << " num_groups=" << num_groups << std::endl;
    }

    // 6) Build checkpoint chain with fused single-batch transitions:
    //      R_i = Apply(R_{i-1}, post_del(W_{i-1}) U pre_del(W_i) U ins(W_i))
    //    All events in this fused batch have disjoint (u, edge_id) keys.
    phase = Clock::now();
    OuterMap current;
    size_t prev_post_begin = 0;
    size_t prev_post_end = 0;
    const size_t report_every = std::max<size_t>(1, windows.size() / 5);

    for (size_t wi = 0; wi < windows.size(); ++wi) {
      const WinSpec& w = windows[wi];

      // Gather fused batch:
      //  (a) deferred deletions from events[prev_post_begin .. prev_post_end)
      //  (b) pre-deletions at f_i from events[w.ev_begin .. w.ev_first_end)
      //  (c) insertions across W_i from events[w.ev_begin .. w.ev_end)
      const size_t prev_len = prev_post_end - prev_post_begin;
      const size_t cur_len = w.ev_end - w.ev_begin;

      parlay::sequence<Event> batch;
      {
        parlay::sequence<std::uint8_t> f_prev =
            parlay::sequence<std::uint8_t>::uninitialized(prev_len);
        parlay::parallel_for(0, prev_len, [&](size_t i) {
          f_prev[i] = (!events[prev_post_begin + i].insert) ? 1 : 0;
        });
        auto prev_del_idx = parlay::pack_index<size_t>(f_prev);

        const size_t first_len = w.ev_first_end - w.ev_begin;
        parlay::sequence<std::uint8_t> f_cur =
            parlay::sequence<std::uint8_t>::uninitialized(cur_len);
        parlay::parallel_for(0, cur_len, [&](size_t i) {
          const bool in_first = (i < first_len);
          const bool is_ins = events[w.ev_begin + i].insert;
          f_cur[i] = (in_first || is_ins) ? 1 : 0;
        });
        auto cur_idx = parlay::pack_index<size_t>(f_cur);

        const size_t n_prev = prev_del_idx.size();
        const size_t n_cur = cur_idx.size();
        batch = parlay::sequence<Event>::uninitialized(n_prev + n_cur);
        parlay::parallel_for(0, n_prev, [&](size_t i) {
          batch[i] = events[prev_post_begin + prev_del_idx[i]];
        });
        parlay::parallel_for(0, n_cur, [&](size_t i) {
          batch[n_prev + i] = events[w.ev_begin + cur_idx[i]];
        });
      }

      if (!batch.empty()) {
        current = ApplyDisjointBatch(std::move(current), batch);
      }

      // Build compact dirty_edges list for events strictly in (first_time, last_time].
      parlay::sequence<DirtyEdge> dirty_edges;
      parlay::sequence<uintV> dirty_verts;
      parlay::sequence<std::uint32_t> dirty_offsets;
      if (!w.is_exact && store_dirty_edges_ && w.ev_first_end < w.ev_end) {
        const size_t dlen = w.ev_end - w.ev_first_end;
        parlay::sequence<std::uint64_t> keys =
            parlay::sequence<std::uint64_t>::uninitialized(dlen);
        parlay::parallel_for(0, dlen, [&](size_t i) {
          const Event& e = events[w.ev_first_end + i];
          keys[i] = (static_cast<std::uint64_t>(e.u) << 32) |
                    static_cast<std::uint64_t>(e.edge_id);
        });
        parlay::integer_sort_inplace(keys, [](std::uint64_t k) { return k; });
        // Deduplicate edges both born and dying inside (first_time, last_time].
        parlay::sequence<std::uint8_t> uniq =
            parlay::sequence<std::uint8_t>::uninitialized(dlen);
        parlay::parallel_for(0, dlen, [&](size_t i) {
          uniq[i] = (i == 0 || keys[i] != keys[i - 1]) ? 1 : 0;
        });
        auto uniq_idx = parlay::pack_index<size_t>(uniq);
        const size_t m_dirty = uniq_idx.size();
        dirty_edges = parlay::sequence<DirtyEdge>::uninitialized(m_dirty);
        parlay::parallel_for(0, m_dirty, [&](size_t i) {
          const std::uint64_t k = keys[uniq_idx[i]];
          dirty_edges[i] = DirtyEdge{
              static_cast<uintV>(k >> 32),
              static_cast<EdgeKey>(k & 0xFFFFFFFFULL)};
        });
        // Index distinct dirty vertices and their CSR offsets into dirty_edges.
        parlay::sequence<std::uint8_t> v_start =
            parlay::sequence<std::uint8_t>::uninitialized(m_dirty);
        parlay::parallel_for(0, m_dirty, [&](size_t i) {
          v_start[i] = (i == 0 || dirty_edges[i].u != dirty_edges[i - 1].u) ? 1 : 0;
        });
        auto v_pos = parlay::pack_index<size_t>(v_start);
        const size_t nv = v_pos.size();
        dirty_verts = parlay::sequence<uintV>::uninitialized(nv);
        dirty_offsets = parlay::sequence<std::uint32_t>::uninitialized(nv + 1);
        parlay::parallel_for(0, nv, [&](size_t i) {
          dirty_verts[i] = dirty_edges[v_pos[i]].u;
          dirty_offsets[i] = static_cast<std::uint32_t>(v_pos[i]);
        });
        dirty_offsets[nv] = static_cast<std::uint32_t>(m_dirty);
      }

      blocks_.emplace_back(w.first_time, w.last_time, w.is_exact, current,
                           std::move(dirty_edges), std::move(dirty_verts),
                           std::move(dirty_offsets));

      // Defer deletions in (first_time, last_time] to next window's transition.
      if (w.is_exact) {
        prev_post_begin = 0;
        prev_post_end = 0;
      } else {
        prev_post_begin = w.ev_first_end;
        prev_post_end = w.ev_end;
      }

      if (verbose_ && ((wi + 1) % report_every == 0 || wi + 1 == windows.size())) {
        std::cerr << "[cf_cpam_build] checkpoints=" << (wi + 1) << "/"
                  << windows.size() << " elapsed_s=" << std::fixed
                  << std::setprecision(3) << elapsed(phase)
                  << std::defaultfloat << std::endl;
      }
    }
    CFCPAMDefaults::last_num_blocks = blocks_.size();
    CFCPAMDefaults::last_effective_W = W;
    size_t ex_cnt = 0;
    for (const auto& b : blocks_) ex_cnt += b.is_exact ? 1 : 0;
    CFCPAMDefaults::last_exact_blocks = ex_cnt;
    if (verbose_) {
      std::cerr << "[cf_cpam_build] phase=index done_s=" << elapsed(build_begin)
                << std::endl;
    }
  }

  // Apply a parallel batch of events with guaranteed disjoint (u, edge_id) keys.
  OuterMap ApplyDisjointBatch(OuterMap base, parlay::sequence<Event>& batch) const {
    using Clock = std::chrono::steady_clock;
    auto sec = [](auto a, auto b) {
      return std::chrono::duration<double>(b - a).count();
    };
    const auto T0 = Clock::now();
    const size_t count = batch.size();
    if (count == 0) return base;

    // Sort by (u, edge_id) using 64-bit integer sort.
    parlay::integer_sort_inplace(batch, [](const Event& e) -> std::uint64_t {
      return (static_cast<std::uint64_t>(e.u) << 32) |
             static_cast<std::uint64_t>(e.edge_id);
    });
    const auto T_sort = Clock::now();

    // Locate contiguous slices per vertex u.
    parlay::sequence<std::uint8_t> row_start_flag =
        parlay::sequence<std::uint8_t>::uninitialized(count);
    parlay::parallel_for(0, count, [&](size_t i) {
      row_start_flag[i] = (i == 0 || batch[i].u != batch[i - 1].u) ? 1 : 0;
    });
    auto row_starts = parlay::pack_index<size_t>(row_start_flag);
    const size_t num_rows = row_starts.size();
    const auto T_group = Clock::now();

    // Update InnerMaps in parallel (small stack buffers avoid heap churn).
    parlay::sequence<RowUpdate> row_updates(num_rows);
    parlay::parallel_for(0, num_rows, [&](size_t x) {
      const size_t l = row_starts[x];
      const size_t r = (x + 1 < num_rows) ? row_starts[x + 1] : count;
      const uintV u = batch[l].u;
      auto old_inner = base.find(u);
      InnerMap inner = old_inner.has_value() ? *old_inner : InnerMap();

      size_t d_count = 0;
      size_t i_count = 0;
      EdgeKey single_del = 0;
      EdgeKey single_ins = 0;
      for (size_t k = l; k < r; ++k) {
        if (batch[k].insert) {
          ++i_count;
          single_ins = batch[k].edge_id;
        } else {
          ++d_count;
          single_del = batch[k].edge_id;
        }
      }

      constexpr size_t kStackCap = 64;
      EdgeKey del_stack[kStackCap];
      EdgeKey ins_stack[kStackCap];
      parlay::sequence<EdgeKey> del_heap;
      parlay::sequence<EdgeKey> ins_heap;
      EdgeKey* del_ptr = del_stack;
      EdgeKey* ins_ptr = ins_stack;
      if (d_count > kStackCap) {
        del_heap = parlay::sequence<EdgeKey>::uninitialized(d_count);
        del_ptr = del_heap.data();
      }
      if (i_count > kStackCap) {
        ins_heap = parlay::sequence<EdgeKey>::uninitialized(i_count);
        ins_ptr = ins_heap.data();
      }
      if (d_count > 1 || i_count > 1) {
        size_t dp = 0, ip = 0;
        for (size_t k = l; k < r; ++k) {
          if (batch[k].insert) {
            if (i_count > 1) ins_ptr[ip++] = batch[k].edge_id;
          } else {
            if (d_count > 1) del_ptr[dp++] = batch[k].edge_id;
          }
        }
      }

      if (d_count == 1) {
        inner = InnerMap::remove(std::move(inner), single_del);
      } else if (d_count > 1) {
        auto s = parlay::make_slice(del_ptr, del_ptr + d_count);
        inner = InnerMap::multi_delete_sorted(std::move(inner), s);
      }
      if (i_count == 1) {
        inner = InnerMap::insert(std::move(inner), single_ins);
      } else if (i_count > 1) {
        auto replace_empty = [](const parlay::empty&, const parlay::empty&) {
          return parlay::empty{};
        };
        auto s = parlay::make_slice(ins_ptr, ins_ptr + i_count);
        inner = InnerMap::multi_insert_sorted(std::move(inner), s, replace_empty);
      }

      RowUpdate upd;
      upd.u = u;
      upd.existed = old_inner.has_value();
      upd.inner = std::move(inner);
      row_updates[x] = std::move(upd);
    });
    const auto T_inner = Clock::now();

    // Separate surviving updates and empty-row deletions for OuterMap.
    parlay::sequence<size_t> live_flag =
        parlay::sequence<size_t>::uninitialized(num_rows);
    parlay::sequence<size_t> del_flag =
        parlay::sequence<size_t>::uninitialized(num_rows);
    parlay::parallel_for(0, num_rows, [&](size_t x) {
      const bool live = row_updates[x].inner.size() != 0;
      live_flag[x] = live ? 1 : 0;
      del_flag[x] = (!live && row_updates[x].existed) ? 1 : 0;
    });
    auto live_scan = parlay::scan(live_flag);
    auto del_scan = parlay::scan(del_flag);
    const size_t num_live = live_scan.second;
    const size_t num_del = del_scan.second;

    parlay::sequence<std::tuple<uintV, InnerMap>> outer_updates(num_live);
    parlay::sequence<uintV> outer_deletes =
        parlay::sequence<uintV>::uninitialized(num_del);
    parlay::parallel_for(0, num_rows, [&](size_t x) {
      if (live_flag[x]) {
        outer_updates[live_scan.first[x]] =
            std::make_tuple(row_updates[x].u, std::move(row_updates[x].inner));
      } else if (del_flag[x]) {
        outer_deletes[del_scan.first[x]] = row_updates[x].u;
      }
    });
    const auto T_compact = Clock::now();

    OuterMap out = std::move(base);
    if (num_del != 0) {
      auto s = parlay::make_slice(outer_deletes.begin(), outer_deletes.end());
      out = OuterMap::multi_delete_sorted(std::move(out), s);
    }
    const auto T_odel = Clock::now();
    if (num_live != 0) {
      auto replace_inner = [](const InnerMap&, const InnerMap& nw) { return nw; };
      auto s = parlay::make_slice(outer_updates.begin(), outer_updates.end());
      out = OuterMap::multi_insert_sorted(std::move(out), s, replace_inner);
    }
    const auto T_oins = Clock::now();
    if (verbose_) {
      std::cerr << "[cf_apply] cnt=" << count << " rows=" << num_rows
                << " odel=" << num_del << " oins=" << num_live
                << " sort=" << std::fixed << std::setprecision(3) << sec(T0, T_sort)
                << " grp=" << sec(T_sort, T_group)
                << " inn=" << sec(T_group, T_inner)
                << " cmp=" << sec(T_inner, T_compact)
                << " od=" << sec(T_compact, T_odel)
                << " oi=" << sec(T_odel, T_oins)
                << " tot=" << sec(T0, T_oins) << std::defaultfloat << std::endl;
    }
    return out;
  }

  const Predicate* FindCover(const std::vector<Predicate>& predicates) const {
    for (const auto& p : predicates) {
      if (p.kind() == PredicateKind::kCover) return &p;
    }
    return nullptr;
  }
};

#endif  // COVER_FILTER_CPAM_CONTAINER_H_
