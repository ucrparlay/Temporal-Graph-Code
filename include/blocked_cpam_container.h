#ifndef CPAM_CONTAINER_H_
#define CPAM_CONTAINER_H_
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cassert>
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
// Blocked nested-CPAM container for interval temporal graphs.
//
// Snapshot representation:
//
//   OuterMap : source vertex -> InnerMap
//   InnerMap : active local edge ids for that source vertex
//
// History representation:
//
//   - Consecutive timestamp groups are packed into blocks containing at least
//     TargetUpdatesPerBlock endpoint updates whenever possible.
//   - A timestamp group is NEVER split across blocks.
//   - Only one persistent whole-graph checkpoint is retained per block: the
//     snapshot after the last timestamp in that block.
//   - To answer Cover(t) inside a block, start from the previous checkpoint
//     and batch-apply only the prefix of this block with time <= t.

// Exact, parallel-safe pointer identity deduplication without modifying CPAM.
// A 4-KiB bitmap page covers a 256-KiB pointer-address range, assuming
// at least 8-byte-aligned node allocations (true on x86-64 malloc/new).
// Allocation is sparse: only address ranges with encountered nodes have pages.
namespace cpam_index_size_detail {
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
    // CPAM node allocations are aligned on the target x86-64 platform.
    assert(ptr != nullptr && (address & 7) == 0);

    // 5 radix steps * 10 bits cover all 64-bit user addresses.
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
}  // namespace cpam_index_size_detail

template <typename WeightType, typename TemporalType = TimeInterval,
          size_t InnerBlockSize = 256, size_t OuterBlockSize = 32>
class CPAMContainer {
 public:
  static_assert(std::is_same_v<TemporalType, TimeInterval>,
                "CPAMContainer is specialized for TimeInterval graphs.");
  using Edge = TemporalEdge<WeightType, TemporalType>;
  using Predicate = TemporalPredicate<TemporalType, Edge>;
  using PredicateKind = typename Predicate::Kind;
  using EdgeKey = std::uint32_t;
 private:
  // -------------------- nested CPAM snapshot --------------------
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
  // time order is needed for query replay; u/edge_id are needed for block
  // reduction and nested-CPAM updates.
  struct Event {
    uintT time;
    uintV u;
    EdgeKey edge_id;
    bool insert;
  };
  // Snapshot AFTER every event in [event_begin, event_end), i.e. after
  // last_time.  The checkpoint before block i is blocks_[i-1].checkpoint.
  struct Block {
    uintT first_time;
    uintT last_time;
    size_t event_begin;
    size_t event_end;
    OuterMap checkpoint;
    Block(uintT first, uintT last, size_t begin, size_t end,
          const OuterMap& root)
        : first_time(first),
          last_time(last),
          event_begin(begin),
          event_end(end),
          checkpoint(root) {}
  };
  struct RowUpdate {
    uintV u = 0;
    bool existed = false;
    InnerMap inner;
  };
 public:
  explicit CPAMContainer(uintV n, size_t target_updates_per_block = 65536 * 2)
      : n_(n),
        m_(0),
        adj_(n),
        target_updates_per_block_(target_updates_per_block) {
    if (target_updates_per_block_ == 0) {
      throw std::invalid_argument(
          "CPAMContainer: target_updates_per_block must be positive");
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
    std::cerr << "[cpam_build] begin n=" << n_
              << " intervals=" << m_
              << " target_updates_per_block=" << target_updates_per_block_
              << std::endl;
    // ---------- immutable per-vertex temporal-edge storage ----------
    auto phase = Clock::now();
    parlay::sequence<Edge> all = edge_set;
    parlay::sort_inplace(all, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) return a.u < b.u;
      if (a.v != b.v) return a.v < b.v;
      if (a.temporal_info.first != b.temporal_info.first) {
        return a.temporal_info.first < b.temporal_info.first;
      }
      return a.temporal_info.second < b.temporal_info.second;
    });
    std::cerr << "[cpam_build] phase=sort_edges done_s="
              << seconds_since(phase) << std::endl;
    // Linear O(n+m) source ranges.  Avoid n independent lower_bounds.
    phase = Clock::now();
    parlay::sequence<size_t> start(static_cast<size_t>(n_) + 1, 0);
    size_t pos = 0;
    for (uintV u = 0; u < n_; ++u) {
      start[static_cast<size_t>(u)] = pos;
      while (pos < all.size() && all[pos].u == u) ++pos;
    }
    start[static_cast<size_t>(n_)] = all.size();
    if (pos != all.size()) {
      throw std::runtime_error("CPAMContainer: edge source id exceeds n");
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
      } else {
        std::copy(all.begin() + l, all.begin() + r, adj_[uu].begin());
      }
    });
    all = parlay::sequence<Edge>();
    start = parlay::sequence<size_t>();
    std::cerr << "[cpam_build] phase=build_adj done_s="
              << seconds_since(phase) << std::endl;
    BuildBlockedIndex();
    std::cerr << "[cpam_build] done total_s=" << seconds_since(init_begin)
              << " blocks=" << blocks_.size()
              << " endpoint_events=" << events_.size() << std::endl;
  }

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }
  size_t out_degree(uintV u) const { return adj_[u].size(); }
  const parlay::sequence<Edge>& get_edges_ref(uintV u) const { return adj_[u]; }
  parlay::sequence<Edge> get_edges(uintV u) const { return adj_[u]; }
  parlay::sequence<Edge> query(
      uintV u, const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return get_edges(u);
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr) {
      auto out = MaterializeCover(u, static_cast<uintT>(cover->ts()));
      if (predicates.size() == 1) return out;
      return parlay::filter(out, [&](const Edge& e) {
        return MatchAllPredicates(predicates, e);
      });
    }
    return parlay::filter(adj_[u], [&](const Edge& e) {
      return MatchAllPredicates(predicates, e);
    });
  }
  // -------------------- query --------------------
  // Return snapshot G_t.  This is O(log #blocks) to locate the block plus one
  // bounded batch replay when t lies inside a block.  If t is at/after that
  // block's last event timestamp, the retained checkpoint is returned directly.
  OuterMap SnapshotAt(uintT t) const {
    if (blocks_.empty() || t < blocks_.front().first_time) {
      return OuterMap();
    }
    // Predecessor by block.first_time.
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
    const size_t bi = lo - 1;
    const Block& block = blocks_[bi];
    // Includes the whole last timestamp group, so checkpoint is exactly G_t
    // for t == last_time and remains valid until the next event timestamp.
    if (t >= block.last_time) {
      return block.checkpoint;
    }
    OuterMap base = (bi == 0) ? OuterMap() : blocks_[bi - 1].checkpoint;
    const size_t replay_end = UpperBoundTime(
        block.event_begin, block.event_end, t);
    return ApplyEventRangeBatched(base, block.event_begin, replay_end);
  }
  size_t num_neighbors(uintV u,
                       const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) return out_degree(u);
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr && predicates.size() == 1) {
      OuterMap graph = SnapshotAt(static_cast<uintT>(cover->ts()));
      auto inner = graph.find(u);
      return inner.has_value() ? inner->size() : 0;
    }
    return query(u, predicates).size();
  }
  template <class Visitor>
  void for_each_cover(uintV u, uintT t, Visitor&& vis) const {
    OuterMap graph = SnapshotAt(t);
    auto inner = graph.find(u);
    if (!inner.has_value()) return;
    const auto& raw = adj_[u];
    InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
      vis(raw[static_cast<size_t>(edge_id)]);
    });
  }
  template <class Visitor>
  void for_each_cover_parallel(uintV u, uintT t, Visitor&& vis) const {
    OuterMap graph = SnapshotAt(t);
    auto inner = graph.find(u);
    if (!inner.has_value()) return;
    const auto& raw = adj_[u];
    constexpr size_t kParallelThreshold = 2048;
    if (inner->size() < kParallelThreshold) {
      InnerMap::foreach_seq(*inner, [&](const auto& edge_id) {
        vis(raw[static_cast<size_t>(edge_id)]);
      });
    } else {
      InnerMap::foreach_index(*inner, [&](const auto& edge_id, size_t /*i*/) {
        vis(raw[static_cast<size_t>(edge_id)]);
      });
    }
  }
  // Exact retained CPAM index size, excluding adj_. Read-only, no CPAM edits.
  // Each live node pointer is counted once across all persistent checkpoints.
  size_t index_size_bytes() const {
    using OuterTree = typename OuterMap::Tree;
    using InnerTree = typename InnerMap::Tree;

    cpam_index_size_detail::ConcurrentPointerBitmap seen;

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

      // Fork only for large outer subtrees. This avoids creating huge numbers
      // of tiny tasks, while parallelizing the first large checkpoint too.
      if (OuterTree::size(p) >= 32768) {
        size_t left = 0, right = 0;
        parlay::par_do(
            [&] { left = self(self, r->lc); },
            [&] { right = self(self, r->rc); });
        return sum + left + right;
      }
      return sum + self(self, r->lc) + self(self, r->rc);
    };

    // Multiple checkpoint roots can be scanned concurrently. CAS/atomic
    // bitmaps prevent both double counting and duplicate subtree traversal.
    parlay::sequence<size_t> checkpoint_bytes(blocks_.size(), 0);
    parlay::parallel_for(0, blocks_.size(), [&](size_t i) {
      checkpoint_bytes[i] = visit_outer(visit_outer, blocks_[i].checkpoint.root);
    }, 1);

    // Event and block arrays: preserve the original .size() accounting policy.
    size_t bytes = events_.size() * sizeof(Event)
                 + blocks_.size() * sizeof(Block);
    for (size_t b : checkpoint_bytes) bytes += b;
    return bytes;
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
        // Reconstruct once for this call, then apply remaining predicates.
        OuterMap graph = SnapshotAt(t);
        auto inner = graph.find(u);
        if (!inner.has_value()) return;
        const auto& raw = adj_[u];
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
  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover};
  }
  void extract_cover_dense(uintT t, parlay::sequence<size_t>& offsets,
                           parlay::sequence<uintV>& edges) const {
    using TimerClock = std::chrono::steady_clock;
    auto sec = [](auto a, auto b) {
      return std::chrono::duration<double>(b - a).count();
    };
    const auto T0 = TimerClock::now();
    OuterMap empty_base;
    const OuterMap* base = &empty_base;
    parlay::sequence<RowUpdate> overlay;
    size_t replay_events = 0;
    size_t block_events = 0;
    bool checkpoint_hit = false;
    if (!blocks_.empty() && t >= blocks_.front().first_time) {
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
      const size_t bi = lo - 1;
      const Block& block = blocks_[bi];
      block_events = block.event_end - block.event_begin;
      if (t >= block.last_time) {
        // The retained checkpoint already is G_t.
        base = &block.checkpoint;
        checkpoint_hit = true;
      } else {
        base = (bi == 0) ? &empty_base : &blocks_[bi - 1].checkpoint;
        const size_t replay_end =
            UpperBoundTime(block.event_begin, block.event_end, t);
        replay_events = replay_end - block.event_begin;
        overlay = BuildRowOverlay(*base, block.event_begin, replay_end, true);
      }
    }
    const auto T_overlay = TimerClock::now();
    // ------------------------------------------------------------
    // 2. Build degrees directly in offsets[0:n).
    //
    //    The old implementation allocated degree[n], then parlay::scan()
    //    allocated prefix[n], then copied prefix -> offsets.  Here offsets is
    //    both the degree workspace and the final exclusive-prefix array.
    // ------------------------------------------------------------
    const size_t nn = static_cast<size_t>(n_);
    offsets = parlay::sequence<size_t>(nn + 1, 0);
    // Dense byte mask lets the checkpoint traversal skip rows replaced by the
    // sparse overlay.  Mark overlay rows first so each degree is written once.
    parlay::sequence<std::uint8_t> affected(nn, 0);
    parlay::parallel_for(0, overlay.size(), [&](size_t i) {
      const uintV u = overlay[i].u;
      const size_t uu = static_cast<size_t>(u);
      affected[uu] = 1;
      offsets[uu] = overlay[i].inner.size();
    });
    OuterMap::foreach_index(*base, [&](const auto& entry, size_t /*i*/) {
      const uintV u = std::get<0>(entry);
      const size_t uu = static_cast<size_t>(u);
      if (affected[uu]) return;
      offsets[uu] = std::get<1>(entry).size();
    });
    const auto T_degree = TimerClock::now();

    auto degree_slice =
        parlay::make_slice(offsets.begin(), offsets.begin() + nn);
    const size_t total_edges = parlay::scan_inplace(degree_slice);
    offsets[nn] = total_edges;
    const auto T_scan = TimerClock::now();
    edges = parlay::sequence<uintV>::uninitialized(total_edges);
    uintV* const out_edges = edges.data();
    constexpr size_t kFillParallelThreshold = 512;
    auto fill_inner = [&](uintV u, const InnerMap& inner) {
      const size_t uu = static_cast<size_t>(u);
      const Edge* const raw = adj_[uu].data();
      uintV* const dst = out_edges + offsets[uu];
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
    };
    // Unaffected rows come directly from the checkpoint.
    OuterMap::foreach_index(*base, [&](const auto& entry, size_t /*i*/) {
      const uintV u = std::get<0>(entry);
      if (affected[static_cast<size_t>(u)]) return;
      fill_inner(u, std::get<1>(entry));
    });
    // Affected rows come from the sparse overlay.
    parlay::parallel_for(0, overlay.size(), [&](size_t i) {
      const auto& update = overlay[i];
      if (update.inner.size() != 0) {
        fill_inner(update.u, update.inner);
      }
    });
    const auto T_fill = TimerClock::now();
    std::cout << "[cpam_extract_overlay]"
              << " checkpoint_hit=" << checkpoint_hit
              << " block_events=" << block_events
              << " replay_events=" << replay_events
              << " affected_rows=" << overlay.size()
              << " fill_parallel_threshold=" << kFillParallelThreshold
              << " overlay_s=" << sec(T0, T_overlay)
              << " degree_s=" << sec(T_overlay, T_degree)
              << " scan_s=" << sec(T_degree, T_scan)
              << " fill_s=" << sec(T_scan, T_fill)
              << " total_s=" << sec(T0, T_fill) << " m=" << total_edges
              << std::endl;
  }
  // Optional diagnostics; additive and does not change the old interface.
  size_t num_blocks() const { return blocks_.size(); }
  size_t target_updates_per_block() const { return target_updates_per_block_; }
 private:
  uintV n_ = 0;
  size_t m_ = 0;
  // Stable immutable full temporal edges.
  parlay::sequence<parlay::sequence<Edge>> adj_;
  // Sorted endpoint-update log retained for bounded within-block replay.
  parlay::sequence<Event> events_;
  // One persistent whole-graph nested-CPAM checkpoint per block.
  std::vector<Block> blocks_;
  // Runtime-tunable so block-size sweeps do not require recompilation.
  size_t target_updates_per_block_ = 65536;
  // -------------------- build --------------------
  void BuildBlockedIndex() {
    using Clock = std::chrono::steady_clock;
    const auto build_begin = Clock::now();
    auto elapsed = [](const auto& begin) {
      return std::chrono::duration<double>(Clock::now() - begin).count();
    };
    blocks_.clear();
    events_ = parlay::sequence<Event>();
    if (m_ == 0) {
      std::cerr << "[cpam_build] phase=index empty_graph" << std::endl;
      return;
    }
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
          "CPAMContainer: vertex degree exceeds 32-bit local edge-id capacity");
    }
    if (bad_interval.load(std::memory_order_relaxed)) {
      throw std::runtime_error("CPAMContainer: interval edge has r < l");
    }
    auto event_scan = parlay::scan(event_counts);
    auto& event_offsets = event_scan.first;
    const size_t total_events = event_scan.second;
    std::cerr << "[cpam_build] phase=count_events done_s=" << elapsed(phase)
              << " endpoint_events=" << total_events << std::endl;
    // 2) Materialize endpoint events.
    phase = Clock::now();
    events_ = parlay::sequence<Event>::uninitialized(total_events);
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      const auto& row = adj_[uu];
      size_t w = event_offsets[uu];
      const uintV u = static_cast<uintV>(uu);
      for (size_t j = 0; j < row.size(); ++j) {
        const Edge& e = row[j];
        const uintT l = static_cast<uintT>(e.temporal_info.first);
        const uintT r = static_cast<uintT>(e.temporal_info.second);
        const EdgeKey id = static_cast<EdgeKey>(j);
        events_[w++] = Event{l, u, id, true};
        if (r != kMaxTime) {
          events_[w++] = Event{static_cast<uintT>(r + 1), u, id, false};
        }
      }
    });
    event_counts = parlay::sequence<size_t>();
    std::cerr << "[cpam_build] phase=make_events done_s=" << elapsed(phase)
              << std::endl;
    // 3) Global time-order sort required by block lookup/query replay.
    phase = Clock::now();
    std::cerr << "[cpam_build] phase=sort_events begin count=" << total_events
              << std::endl;
    parlay::sort_inplace(events_, [](const Event& a, const Event& b) {
      if (a.time != b.time) return a.time < b.time;
      if (a.u != b.u) return a.u < b.u;
      if (a.insert != b.insert) return a.insert < b.insert;
      return a.edge_id < b.edge_id;
    });
    std::cerr << "[cpam_build] phase=sort_events done_s=" << elapsed(phase)
              << std::endl;
    // 4) Partition by update count, never splitting one timestamp group.
    phase = Clock::now();
    std::vector<std::pair<size_t, size_t>> ranges;
    ranges.reserve(total_events / target_updates_per_block_ + 1);
    size_t block_begin = 0;
    size_t p = 0;
    size_t updates_in_block = 0;
    size_t max_block_updates = 0;
    while (p < events_.size()) {
      const uintT t = events_[p].time;
      size_t q = p + 1;
      while (q < events_.size() && events_[q].time == t) ++q;
      updates_in_block += q - p;
      p = q;
      if (updates_in_block >= target_updates_per_block_) {
        ranges.emplace_back(block_begin, p);
        max_block_updates = std::max(max_block_updates, p - block_begin);
        block_begin = p;
        updates_in_block = 0;
      }
    }
    if (block_begin < events_.size()) {
      ranges.emplace_back(block_begin, events_.size());
      max_block_updates =
          std::max(max_block_updates, events_.size() - block_begin);
    }
    blocks_.reserve(ranges.size());
    std::cerr << "[cpam_build] phase=partition done_s=" << elapsed(phase)
              << " blocks=" << ranges.size()
              << " max_block_updates=" << max_block_updates << std::endl;
    // 5) Sequential checkpoint chain. Each individual block update is batched.
    phase = Clock::now();
    std::cerr << "[cpam_build] phase=checkpoints begin blocks=" << ranges.size()
              << std::endl;
    OuterMap current;
    const size_t report_every = std::max<size_t>(1, ranges.size() / 10);
    size_t processed_events = 0;
    for (size_t bi = 0; bi < ranges.size(); ++bi) {
      const auto [begin, end] = ranges[bi];
      current = ApplyEventRangeBatched(std::move(current), begin, end);
      blocks_.emplace_back(events_[begin].time, events_[end - 1].time,
                           begin, end, current);
  //blocks_.emplace_back(events_[begin].time, events_[end - 1].time,
        //             begin, end, OuterMap());
      processed_events += end - begin;
      if ((bi + 1) % report_every == 0 || bi + 1 == ranges.size()) {
        const double pct = ranges.empty()
                               ? 100.0
                               : 100.0 * static_cast<double>(bi + 1) /
                                     static_cast<double>(ranges.size());
        std::cerr << "[cpam_build] phase=checkpoints progress="
                  << (bi + 1) << "/" << ranges.size()
                  << " (" << std::fixed << std::setprecision(1) << pct << "%)"
                  << " events=" << processed_events << "/" << total_events
                  << " elapsed_s=" << std::setprecision(3) << elapsed(phase)
                  << std::defaultfloat << std::endl;
      }
    }
    std::cerr << "[cpam_build] phase=checkpoints done_s=" << elapsed(phase)
              << std::endl;
    std::cerr << "[cpam_build] phase=index done_s=" << elapsed(build_begin)
              << std::endl;
  }
  OuterMap ApplyEventRangeBatched(OuterMap base,
                                  size_t begin,
                                  size_t end,
                                  bool profile = false) const {
    using TimerClock = std::chrono::steady_clock;
    auto sec = [](auto a, auto b) {
      return std::chrono::duration<double>(b - a).count();
    };
    const auto T0 = TimerClock::now();
    if (begin >= end) {
      if (profile) {
        std::cout
            << "[cpam_apply]"
            << " input=0 net=0 rows=0"
            << " total_s=0"
            << std::endl;
      }
      return base;
    }
    const size_t count = end - begin;
    // 1. Copy bounded block/prefix.
    parlay::sequence<Event> batch =
        parlay::tabulate(
            count,
            [&](size_t i) { return events_[begin + i]; });
    const auto T_copy = TimerClock::now();
    // 2. Sort by (u, edge_id, time).
    //
    // Events belonging to the same interval become adjacent.
    parlay::sort_inplace(
        batch,
        [](const Event& a, const Event& b) {
          if (a.u != b.u) return a.u < b.u;
          if (a.edge_id != b.edge_id) return a.edge_id < b.edge_id;
          if (a.time != b.time) return a.time < b.time;
          return a.insert < b.insert;
        });
    const auto T_sort = TimerClock::now();
    // ------------------------------------------------------------
    // 3. Cancel intervals whose insertion and deletion both occur
    //    inside this range.
    //
    // For a valid interval, (u, edge_id) has at most two endpoint
    // events. Only singleton groups affect the final snapshot.
    // ------------------------------------------------------------
    parlay::sequence<std::uint8_t> singleton_flag =
        parlay::sequence<std::uint8_t>::uninitialized(count);
    parlay::parallel_for(
        0, count,
        [&](size_t i) {
          const bool same_prev =
              i != 0 &&
              batch[i - 1].u == batch[i].u &&
              batch[i - 1].edge_id == batch[i].edge_id;
          const bool same_next =
              i + 1 != count &&
              batch[i + 1].u == batch[i].u &&
              batch[i + 1].edge_id == batch[i].edge_id;
          singleton_flag[i] =
              (!same_prev && !same_next) ? 1 : 0;
        });
    auto net_index = parlay::pack_index(singleton_flag);
    if (net_index.empty()) {
      const auto T_end = TimerClock::now();
      if (profile) {
        std::cout
            << "[cpam_apply]"
            << " input=" << count
            << " net=0"
            << " rows=0"
            << " copy_s=" << sec(T0, T_copy)
            << " sort_s=" << sec(T_copy, T_sort)
            << " reduce_s=" << sec(T_sort, T_end)
            << " total_s=" << sec(T0, T_end)
            << std::endl;
      }
      return base;
    }
    parlay::sequence<Event> net =
        parlay::tabulate(
            net_index.size(),
            [&](size_t i) { return batch[net_index[i]]; });
    const auto T_reduce = TimerClock::now();
    // ------------------------------------------------------------
    // 4. Locate one contiguous slice [row_start,row_end) for each u.
    //
    // net is already sorted by (u,edge_id), so there is NO need
    // to create global deletes/inserts and binary-search them again.
    // ------------------------------------------------------------
    parlay::sequence<std::uint8_t> row_start_flag =
        parlay::sequence<std::uint8_t>::uninitialized(net.size());
    parlay::parallel_for(
        0, net.size(),
        [&](size_t i) {
          row_start_flag[i] =
              (i == 0 || net[i].u != net[i - 1].u)
                  ? 1
                  : 0;
        });
    auto row_starts = parlay::pack_index(row_start_flag);
    const size_t num_rows = row_starts.size();
    const auto T_group = TimerClock::now();
    // ------------------------------------------------------------
    // 5. Update different InnerMaps in parallel.
    // ------------------------------------------------------------
    parlay::sequence<RowUpdate> row_updates(num_rows);
    parlay::parallel_for(
        0, num_rows,
        [&](size_t x) {
          const size_t l = row_starts[x];
          const size_t r =
              (x + 1 < num_rows)
                  ? row_starts[x + 1]
                  : net.size();
          const uintV u = net[l].u;
          auto old_inner = base.find(u);
          InnerMap inner =
              old_inner.has_value()
                  ? *old_inner
                  : InnerMap();
          // Count insertions/deletions in this row.
          size_t d_count = 0;
          size_t i_count = 0;
          EdgeKey single_delete{};
          EdgeKey single_insert{};
          for (size_t k = l; k < r; ++k) {
            if (net[k].insert) {
              ++i_count;
              single_insert = net[k].edge_id;
            } else {
              ++d_count;
              single_delete = net[k].edge_id;
            }
          }
          // Allocate key arrays only when a true batch operation is needed.
          parlay::sequence<EdgeKey> delete_keys;
          parlay::sequence<EdgeKey> insert_keys;
          if (d_count > 1) {
            delete_keys =
                parlay::sequence<EdgeKey>::uninitialized(d_count);
          }
          if (i_count > 1) {
            insert_keys =
                parlay::sequence<EdgeKey>::uninitialized(i_count);
          }
          // net[l:r) is ordered by edge_id, so filtering in-place
          // preserves the sorted-key requirement of CPAM.
          if (d_count > 1 || i_count > 1) {
            size_t dp = 0;
            size_t ip = 0;
            for (size_t k = l; k < r; ++k) {
              if (net[k].insert) {
                if (i_count > 1) {
                  insert_keys[ip++] = net[k].edge_id;
                }
              } else {
                if (d_count > 1) {
                  delete_keys[dp++] = net[k].edge_id;
                }
              }
            }
          }
          // Deletes first, matching the original implementation.
          if (d_count == 1) {
            inner = InnerMap::remove(
                std::move(inner),
                single_delete);
          } else if (d_count > 1) {
            auto key_slice =
                parlay::make_slice(
                    delete_keys.begin(),
                    delete_keys.end());
            inner = InnerMap::multi_delete_sorted(
                std::move(inner),
                key_slice);
          }
          // Then inserts.
          if (i_count == 1) {
            inner = InnerMap::insert(
                std::move(inner),
                single_insert);
          } else if (i_count > 1) {
            auto replace_empty =
                [](const parlay::empty&,
                   const parlay::empty&) { return parlay::empty{}; };
            auto key_slice =
                parlay::make_slice(
                    insert_keys.begin(),
                    insert_keys.end());
            inner = InnerMap::multi_insert_sorted(
                std::move(inner),
                key_slice,
                replace_empty);
          }
          RowUpdate update;
          update.u = u;
          update.existed = old_inner.has_value();
          update.inner = std::move(inner);
          row_updates[x] = std::move(update);
        });
    const auto T_inner = TimerClock::now();

    parlay::sequence<size_t> live_flag =
        parlay::sequence<size_t>::uninitialized(num_rows);
    parlay::sequence<size_t> delete_flag =
        parlay::sequence<size_t>::uninitialized(num_rows);
    parlay::parallel_for(
        0, num_rows,
        [&](size_t x) {
          const bool live =
              row_updates[x].inner.size() != 0;
          live_flag[x] =
              live ? 1 : 0;
          delete_flag[x] =
              (!live && row_updates[x].existed)
                  ? 1
                  : 0;
        });
    auto live_scan = parlay::scan(live_flag);
    auto delete_scan = parlay::scan(delete_flag);
    auto& live_pos = live_scan.first;
    auto& delete_pos = delete_scan.first;
    const size_t num_live =
        live_scan.second;
    const size_t num_outer_delete =
        delete_scan.second;
    parlay::sequence<std::tuple<uintV, InnerMap>>
        outer_updates(num_live);
    parlay::sequence<uintV> outer_deletes =
        parlay::sequence<uintV>::uninitialized(
            num_outer_delete);
    parlay::parallel_for(
        0, num_rows,
        [&](size_t x) {
          if (live_flag[x]) {
            outer_updates[live_pos[x]] =
                std::make_tuple(
                    row_updates[x].u,
                    std::move(row_updates[x].inner));
          } else if (delete_flag[x]) {
            outer_deletes[delete_pos[x]] =
                row_updates[x].u;
          }
        });
    const auto T_compact = TimerClock::now();
    // ------------------------------------------------------------
    // 7. One outer delete batch + one outer insert batch.
    // ------------------------------------------------------------
    OuterMap out = std::move(base);
    const auto T_outer_begin = TimerClock::now();
    if (num_outer_delete != 0) {
      auto delete_slice =
          parlay::make_slice(
              outer_deletes.begin(),
              outer_deletes.end());
      out = OuterMap::multi_delete_sorted(
          std::move(out),
          delete_slice);
    }
    const auto T_outer_delete = TimerClock::now();
    if (num_live != 0) {
      auto replace_inner =
          [](const InnerMap& /*old_value*/,
             const InnerMap& new_value) { return new_value; };
      auto update_slice =
          parlay::make_slice(
              outer_updates.begin(),
              outer_updates.end());
      out = OuterMap::multi_insert_sorted(
          std::move(out),
          update_slice,
          replace_inner);
    }
    const auto T_outer_insert = TimerClock::now();
    if (profile) {
      std::cout
          << "[cpam_apply]"
          << " input=" << count
          << " net=" << net.size()
          << " rows=" << num_rows
          << " outer_delete=" << num_outer_delete
          << " outer_update=" << num_live
          << " copy_s="
          << sec(T0, T_copy)
          << " sort_s="
          << sec(T_copy, T_sort)
          << " reduce_s="
          << sec(T_sort, T_reduce)
          << " group_s="
          << sec(T_reduce, T_group)
          << " inner_s="
          << sec(T_group, T_inner)
          << " compact_s="
          << sec(T_inner, T_compact)
          << " outer_delete_s="
          << sec(T_outer_begin, T_outer_delete)
          << " outer_insert_s="
          << sec(T_outer_delete, T_outer_insert)
          << " total_s="
          << sec(T0, T_outer_insert)
          << std::endl;
    }
    return out;
  }
  parlay::sequence<RowUpdate> BuildRowOverlay(
      const OuterMap& base,
      size_t begin,
      size_t end,
      bool profile = false) const {
    using TimerClock = std::chrono::steady_clock;
    auto sec = [](auto a, auto b) {
      return std::chrono::duration<double>(b - a).count();
    };
    const auto T0 = TimerClock::now();
    if (begin >= end) return {};
    const size_t count = end - begin;
    // 1. Copy current block prefix.
    parlay::sequence<Event> batch =
        parlay::tabulate(
            count,
            [&](size_t i) { return events_[begin + i]; });
    const auto T_copy = TimerClock::now();
    // 2. Group identical interval endpoints together.
    parlay::sort_inplace(
        batch,
        [](const Event& a, const Event& b) {
          if (a.u != b.u) return a.u < b.u;
          if (a.edge_id != b.edge_id) return a.edge_id < b.edge_id;
          if (a.time != b.time) return a.time < b.time;
          return a.insert < b.insert;
        });
    const auto T_sort = TimerClock::now();
    // 3. Cancel intervals whose two endpoints both occur
    //    inside this replay range.
    parlay::sequence<std::uint8_t> singleton_flag =
        parlay::sequence<std::uint8_t>::uninitialized(count);
    parlay::parallel_for(
        0, count,
        [&](size_t i) {
          const bool same_prev =
              i != 0 &&
              batch[i - 1].u == batch[i].u &&
              batch[i - 1].edge_id == batch[i].edge_id;
          const bool same_next =
              i + 1 != count &&
              batch[i + 1].u == batch[i].u &&
              batch[i + 1].edge_id == batch[i].edge_id;
          singleton_flag[i] =
              (!same_prev && !same_next) ? 1 : 0;
        });
    auto net_index = parlay::pack_index(singleton_flag);
    if (net_index.empty()) {
      if (profile) {
        const auto T_end = TimerClock::now();
        std::cout
            << "[cpam_overlay]"
            << " input=" << count
            << " net=0 rows=0"
            << " total_s=" << sec(T0, T_end)
            << std::endl;
      }
      return {};
    }
    parlay::sequence<Event> net =
        parlay::tabulate(
            net_index.size(),
            [&](size_t i) { return batch[net_index[i]]; });
    const auto T_reduce = TimerClock::now();
    // 4. Unique affected source vertices.
    parlay::sequence<std::uint8_t> row_start_flag =
        parlay::sequence<std::uint8_t>::uninitialized(net.size());
    parlay::parallel_for(
        0, net.size(),
        [&](size_t i) {
          row_start_flag[i] =
              (i == 0 || net[i].u != net[i - 1].u)
                  ? 1
                  : 0;
        });
    auto row_starts = parlay::pack_index(row_start_flag);
    const size_t num_rows = row_starts.size();
    const auto T_group = TimerClock::now();
    // 5. Compute final InnerMap for every affected vertex.
    parlay::sequence<RowUpdate> row_updates(num_rows);
    parlay::parallel_for(
        0, num_rows,
        [&](size_t x) {
          const size_t l = row_starts[x];
          const size_t r =
              (x + 1 < num_rows)
                  ? row_starts[x + 1]
                  : net.size();
          const uintV u = net[l].u;
          auto old_inner = base.find(u);
          InnerMap inner =
              old_inner.has_value()
                  ? *old_inner
                  : InnerMap();
          size_t d_count = 0;
          size_t i_count = 0;
          EdgeKey single_delete{};
          EdgeKey single_insert{};
          for (size_t k = l; k < r; ++k) {
            if (net[k].insert) {
              ++i_count;
              single_insert = net[k].edge_id;
            } else {
              ++d_count;
              single_delete = net[k].edge_id;
            }
          }
          parlay::sequence<EdgeKey> delete_keys;
          parlay::sequence<EdgeKey> insert_keys;
          if (d_count > 1) {
            delete_keys =
                parlay::sequence<EdgeKey>::uninitialized(d_count);
          }
          if (i_count > 1) {
            insert_keys =
                parlay::sequence<EdgeKey>::uninitialized(i_count);
          }
          if (d_count > 1 || i_count > 1) {
            size_t dp = 0;
            size_t ip = 0;
            for (size_t k = l; k < r; ++k) {
              if (net[k].insert) {
                if (i_count > 1) insert_keys[ip++] = net[k].edge_id;
              } else {
                if (d_count > 1) delete_keys[dp++] = net[k].edge_id;
              }
            }
          }
          // Same semantics as before: delete first.
          if (d_count == 1) {
            inner = InnerMap::remove(
                std::move(inner),
                single_delete);
          } else if (d_count > 1) {
            auto s = parlay::make_slice(
                delete_keys.begin(),
                delete_keys.end());
            inner = InnerMap::multi_delete_sorted(
                std::move(inner), s);
          }
          // Then insert.
          if (i_count == 1) {
            inner = InnerMap::insert(
                std::move(inner),
                single_insert);
          } else if (i_count > 1) {
            auto replace_empty =
                [](const parlay::empty&,
                   const parlay::empty&) { return parlay::empty{}; };
            auto s = parlay::make_slice(
                insert_keys.begin(),
                insert_keys.end());
            inner = InnerMap::multi_insert_sorted(
                std::move(inner),
                s,
                replace_empty);
          }
          RowUpdate update;
          update.u = u;
          update.existed = old_inner.has_value();
          update.inner = std::move(inner);
          row_updates[x] = std::move(update);
        });
    const auto T_inner = TimerClock::now();
    if (profile) {
      std::cout
          << "[cpam_overlay]"
          << " input=" << count
          << " net=" << net.size()
          << " rows=" << num_rows
          << " copy_s=" << sec(T0, T_copy)
          << " sort_s=" << sec(T_copy, T_sort)
          << " reduce_s=" << sec(T_sort, T_reduce)
          << " group_s=" << sec(T_reduce, T_group)
          << " inner_s=" << sec(T_group, T_inner)
          << " total_s=" << sec(T0, T_inner)
          << std::endl;
    }
    return row_updates;
  }
  // First event position in [begin,end) with time > t.
  size_t UpperBoundTime(size_t begin, size_t end, uintT t) const {
    size_t lo = begin;
    size_t hi = end;
    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if (events_[mid].time <= t) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo;
  }
  const Predicate* FindCover(
      const std::vector<Predicate>& predicates) const {
    for (const auto& p : predicates) {
      if (p.kind() == PredicateKind::kCover) return &p;
    }
    return nullptr;
  }
  parlay::sequence<Edge> MaterializeCover(uintV u, uintT t) const {
    OuterMap graph = SnapshotAt(t);
    auto inner = graph.find(u);
    if (!inner.has_value()) return {};
    parlay::sequence<Edge> out(inner->size());
    const auto& raw = adj_[u];
    InnerMap::foreach_index(*inner, [&](const auto& edge_id, size_t i) {
      out[i] = raw[static_cast<size_t>(edge_id)];
    });
    return out;
  }
};
#endif  // CPAM_CONTAINER_H_
