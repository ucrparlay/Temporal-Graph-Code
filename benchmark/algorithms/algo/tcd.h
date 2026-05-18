// Temporal Core Decomposition (TCD) and Optimized TCD (OTCD).
//
// Adapted from Temporal-k-Core-Query-Project/TCD.cpp (the reference
// implementation from the TCD paper). The original code uses fixed-size
// global arrays (VMAX=4M, EMAX=130M, TMAX=1.65B) and reads its own graph
// file. This header:
//   - takes a TGraph and a [ts_start, ts_end] query window
//   - allocates everything dynamically based on n and the number of edges
//     that fall inside the window
//   - replaces the TMAX-sized `ht` array with std::unordered_map so we do
//     not pay 6 GB just to index timestamps
//   - drops the MAX_SPAN^2 prune_flag bookkeeping (it was diagnostic only)
//
// Two query "scopes" are supported per algorithm:
//   single: run one decomposition for the full window [ts_start, ts_end]
//           with the given k. The "largest_core" returned is the size of
//           the surviving k-core (== |Hv| after Decomp(k)).
//   sweep:  the original TCD/OTCD enumeration over every subinterval of
//           [ts_start, ts_end]. Each subinterval triggers a Decomp(k).
//           cells_accessed counts how many subintervals were touched.
//
// In single scope both TCD and OTCD execute the same single Decomp; OTCD's
// pruning machinery only kicks in for sweep scope.

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "algorithms/bench_common.h"

namespace tcd {

struct TCDResult {
  uintV largest_core = 0;    // |k-core| for the full window
  long long cells_accessed = 0;
  long long sqz = 0;
  long long rlc = 0;
  long long tag = 0;
  long long por = 0;
  long long pou = 0;
  long long pol = 0;
};

namespace detail {

struct PairHash {
  size_t operator()(const std::pair<int, int>& p) const noexcept {
    uint64_t a = (uint32_t)p.first;
    uint64_t b = (uint32_t)p.second;
    uint64_t x = (a << 32) | b;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return (size_t)x;
  }
};

}  // namespace detail

class TCDEngine {
 public:
  // Extracts edges in [ts_start, ts_end] from G into the internal arc array.
  // The graph is undirected for k-core purposes; we canonicalize each edge
  // so src<=dst and drop self-loops.
  TCDEngine(const TGraph& G, int32_t ts_start, int32_t ts_end)
      : n_(G.num_vertices()),
        ts_start_(ts_start),
        ts_end_(ts_end) {
    ExtractArcs(G, ts_start, ts_end);
  }

  // Read-only access to the arc count (edges in window after dedup of
  // direction; multi-edges between the same pair at different timestamps
  // count separately, same as the reference TCD implementation).
  size_t num_window_arcs() const { return arcs_.size(); }

  // Single-window decomposition for a given k. Mirrors one tcdop() call.
  TCDResult RunSingle(int k) {
    TCDResult r{};
    BuildTel(ts_start_, ts_end_);
    InitMH(ts_start_, ts_end_);
    Decomp(k);
    r.largest_core = static_cast<uintV>(Mv_.size());
    r.cells_accessed = 1;
    return r;
  }

  // TCD (baseline) sweep: enumerate every subinterval [ts, te] of the
  // window and run Decomp(k) on each. The returned largest_core is the
  // size of the k-core for the FULL window (== |Hv| after the first
  // Trunc+Decomp, captured before the inner loop mutates state).
  TCDResult RunSweepTCD(int k) {
    TCDResult r{};
    BuildTel(ts_start_, ts_end_);
    InitMH(ts_start_, ts_end_);

    cells_ = 0;
    int ql = ts_start_, qr = ts_end_;
    int ts = ql;
    bool full_window_captured = false;
    while (ts <= qr) {
      int te = qr;
      TcdOp(ts, te, k);
      if (TelEmpty()) break;
      if (!full_window_captured) {
        r.largest_core = static_cast<uintV>(Mv_.size());
        full_window_captured = true;
      }
      Bkp();
      while (te >= ts) {
        ++cells_;
        --te;
        TcdOp(ts, te, k);
        if (TelEmpty()) break;
      }
      ++ts;
      Rst();
    }
    if (!full_window_captured) r.largest_core = 0;
    r.cells_accessed = cells_;
    return r;
  }

  // OTCD sweep: same as TCD but with the three pruning rules (PoR, PoU,
  // PoL). The pruning counters are reported in TCDResult.
  TCDResult RunSweepOTCD(int k) {
    TCDResult r{};
    BuildTel(ts_start_, ts_end_);
    InitMH(ts_start_, ts_end_);

    cells_ = sqz_ = rlc_ = tag_ = por_ = pou_ = pol_ = 0;

    int Ts = ts_start_, Te = ts_end_;
    std::unordered_map<int, int> endr;

    int ts = 0, te = 0;
    int _ts = Ts, _te = Te;
    bool full_window_captured = false;

    auto rlc = [&](int new_te) {
      if (new_te < te) {
        ++rlc_;
        ++por_;
      }
      te = new_te;
    };

    auto sqz = [&](int new_ts, int new_te) {
      if (ts < new_ts || te > new_te) {
        ++sqz_;
        if (ts < new_ts) ++pou_;
        if (new_te < te) {
          ++pol_;
          ++por_;
        }
        _ts = new_ts;
        _te = new_te;
      }
    };

    auto tag = [&](int new_ts) {
      if (ts < new_ts) {
        ++tag_;
        ++pou_;
        for (int r2 = ts + 1; r2 <= new_ts; ++r2) {
          auto it = endr.find(r2);
          int prev = (it == endr.end()) ? -1 : it->second;
          int candidate = te + 1;
          endr[r2] = std::max(prev, candidate);
        }
      }
    };

    auto pou_check = [&](int q_ts, int q_te) {
      auto it = endr.find(q_ts);
      return it != endr.end() && it->second >= q_te;
    };

    while (_ts <= _te) {
      ts = _ts;
      te = _te;
      TcdOp(ts, te, k);
      if (TelEmpty()) break;
      if (!full_window_captured && ts == Ts && te == Te) {
        r.largest_core = static_cast<uintV>(Mv_.size());
        full_window_captured = true;
      }
      Bkp();
      sqz(TsHeadVal(), TsTailVal());
      while (ts <= te) {
        ++cells_;
        rlc(TsTailVal());
        tag(TsHeadVal());
        if (pou_check(ts, te)) break;
        --te;
        TcdOp(ts, te, k);
        if (TelEmpty()) break;
      }
      ++_ts;
      Rst();
    }
    if (!full_window_captured) r.largest_core = 0;
    r.cells_accessed = cells_;
    r.sqz = sqz_;
    r.rlc = rlc_;
    r.tag = tag_;
    r.por = por_;
    r.pou = pou_;
    r.pol = pol_;
    return r;
  }

 private:
  // ---- Extraction ---------------------------------------------------------

  void ExtractArcs(const TGraph& G, int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates((Timestamp)ts_start, (Timestamp)ts_end);
    // Single-pass per-vertex extraction. We only keep (src, dst) with
    // src <= dst so each undirected edge appears once even though the
    // benchmark normally loads the graph with --bidirectional=true.
    // We skip self-loops.
    arcs_.clear();
    for (uintV u = 0; u < n_; ++u) {
      auto edges = G.get_edges(u, preds);
      for (const auto& e : edges) {
        if (e.u == e.v) continue;
        if (e.u > e.v) continue;
        arcs_.push_back({(int)e.u, (int)e.v, (int)e.temporal_info});
      }
    }
  }

  // ---- TEL build ----------------------------------------------------------

  void BuildTel(int l, int r) {
    // Sized for the worst case: every arc lies in [l, r]. We compute the
    // exact count first to avoid resizing during construction.
    size_t in_window = 0;
    for (const auto& a : arcs_) {
      if (a.t >= l && a.t <= r) ++in_window;
    }

    hs_.assign(n_, -1);
    hd_.assign(n_, -1);
    ht_.clear();
    ht_.reserve(in_window * 2 + 1);

    spre_.assign(in_window, -1);
    snxt_.assign(in_window, -1);
    dpre_.assign(in_window, -1);
    dnxt_.assign(in_window, -1);
    tpre_.assign(in_window, -1);
    tnxt_.assign(in_window, -1);
    telarc_.assign(in_window, 0);

    idx_ = 0;
    head_ = -1;
    tail_ = -1;

    // Time-list index per unique timestamp, allocated lazily.
    tsarc_.assign(in_window, 0);
    tsnxt_.assign(in_window, -1);
    tspre_.assign(in_window, -1);
    ts_to_pos_.clear();
    ts_to_pos_.reserve(in_window * 2 + 1);
    idt_ = 0;

    // Iterate arcs in the order they appear in arcs_; that matches the
    // reference implementation's behavior (which iterates by arc id).
    for (size_t i = 0; i < arcs_.size(); ++i) {
      const auto& a = arcs_[i];
      if (a.t < l || a.t > r) continue;
      AddArc((int)i, a.src, a.dst, a.t);
    }

    // Build the time list by sorting unique timestamps that ended up with
    // at least one arc. The original code calls addt(t) in sorted order
    // after deduplicating the timestamp vector.
    std::vector<int> ts_vec;
    ts_vec.reserve(ts_to_pos_.size());
    for (const auto& kv : ts_to_pos_) ts_vec.push_back(kv.first);
    std::sort(ts_vec.begin(), ts_vec.end());
    for (int t : ts_vec) AddT(t);
  }

  void InitMH(int l, int r) {
    Mv_.clear();
    Mc_.clear();
    Hv_.clear();
    Mv_.reserve(n_);
    Mc_.reserve(arcs_.size() * 2 + 1);
    for (const auto& a : arcs_) {
      if (a.t < l || a.t > r) continue;
      if (CAdd(a.src, a.dst)) {
        VAdd(a.src);
        VAdd(a.dst);
      }
    }
  }

  // ---- Linked-list mutation helpers --------------------------------------

  void AddArc(int id, int src, int dst, int t) {
    telarc_[idx_] = id;

    // src-indexed list
    snxt_[idx_] = hs_[src];
    spre_[idx_] = -1;
    if (hs_[src] >= 0) spre_[hs_[src]] = idx_;
    hs_[src] = idx_;

    // dst-indexed list
    dnxt_[idx_] = hd_[dst];
    dpre_[idx_] = -1;
    if (hd_[dst] >= 0) dpre_[hd_[dst]] = idx_;
    hd_[dst] = idx_;

    // time-indexed list
    int prev_head = HtHead(t);
    tnxt_[idx_] = prev_head;
    tpre_[idx_] = -1;
    if (prev_head >= 0) tpre_[prev_head] = idx_;
    ht_[t] = idx_;

    ++idx_;
  }

  // Generic doubly-linked-list deletion. `head[i]` is a head pointer; if
  // the deleted node is the head, we advance the head. We do NOT touch
  // `pre`/`next` of the deleted node itself.
  template <class HeadAccessor>
  void DelArcL(HeadAccessor head, std::vector<int>& next,
               std::vector<int>& pre, int i_key, int del_idx) {
    if (head.Get(i_key) == del_idx) {
      head.Set(i_key, next[del_idx]);
      if (next[del_idx] >= 0) pre[next[del_idx]] = -1;
    } else if (next[del_idx] == -1) {
      next[pre[del_idx]] = -1;
    } else {
      next[pre[del_idx]] = next[del_idx];
      pre[next[del_idx]] = pre[del_idx];
    }
  }

  // Time-list insertion / deletion.
  void AddT(int t) {
    int pos = idt_;
    tsarc_[pos] = t;
    tspre_[pos] = tail_;
    tsnxt_[pos] = -1;
    if (tail_ >= 0) tsnxt_[tail_] = pos;
    tail_ = pos;
    if (head_ == -1) head_ = pos;
    ts_to_pos_[t] = pos;
    ++idt_;
  }

  // Delete the time-list node holding timestamp t. The original
  // implementation finds it via lower_bound on tsarc_; we keep a hashmap
  // ts_to_pos_ instead, since once a timestamp's arc list goes empty we
  // never re-add it.
  void DelT(int t) {
    auto it = ts_to_pos_.find(t);
    if (it == ts_to_pos_.end()) return;
    int pos = it->second;
    int p = tspre_[pos];
    int n = tsnxt_[pos];
    if (head_ == pos) head_ = n;
    if (tail_ == pos) tail_ = p;
    if (p >= 0) tsnxt_[p] = n;
    if (n >= 0) tspre_[n] = p;
    ts_to_pos_.erase(it);
  }

  // ---- Update / decomp logic ---------------------------------------------

  bool CAdd(int src, int dst) {
    auto k = std::make_pair(src, dst);
    auto it = Mc_.find(k);
    if (it == Mc_.end()) {
      Mc_.emplace(k, 1);
      return true;
    }
    ++it->second;
    return false;
  }

  void VAdd(int v) {
    auto it = Mv_.find(v);
    int prev = (it == Mv_.end()) ? 0 : it->second;
    if (prev > 0) Hv_.erase({prev, v});
    int next = prev + 1;
    if (it == Mv_.end()) Mv_.emplace(v, next);
    else it->second = next;
    Hv_.insert({next, v});
  }

  bool CUpd(int src, int dst) {
    auto k = std::make_pair(src, dst);
    auto it = Mc_.find(k);
    if (it == Mc_.end()) return false;
    if (--it->second == 0) {
      Mc_.erase(it);
      return true;
    }
    return false;
  }

  void VUpd(int v) {
    auto it = Mv_.find(v);
    if (it == Mv_.end()) return;
    int d = it->second;
    Hv_.erase({d, v});
    int nd = d - 1;
    if (nd > 0) {
      Hv_.insert({nd, v});
      it->second = nd;
    } else {
      Mv_.erase(it);
    }
  }

  // Truncate the TEL so that only arcs with timestamp in [l, r] survive.
  void Trunc(int l, int r) {
    while (head_ >= 0 && tsarc_[head_] < l) {
      int t = tsarc_[head_];
      // Snapshot arc-list head before mutating it.
      int i = HtHead(t);
      while (i >= 0) {
        int id = telarc_[i];
        const auto& a = arcs_[id];
        int next_i = tnxt_[i];

        DelArcL(SrcHead{this}, snxt_, spre_, a.src, i);
        DelArcL(DstHead{this}, dnxt_, dpre_, a.dst, i);
        DelArcL(TimeHead{this}, tnxt_, tpre_, a.t, i);
        // ht_[a.t] is being drained completely; we'll erase it below.
        if (CUpd(a.src, a.dst)) {
          VUpd(a.src);
          VUpd(a.dst);
        }
        i = next_i;
      }
      ht_.erase(t);
      int next_head = tsnxt_[head_];
      ts_to_pos_.erase(t);
      head_ = next_head;
      if (head_ >= 0) tspre_[head_] = -1;
      else tail_ = -1;
    }
    while (tail_ >= 0 && tsarc_[tail_] > r) {
      int t = tsarc_[tail_];
      int i = HtHead(t);
      while (i >= 0) {
        int id = telarc_[i];
        const auto& a = arcs_[id];
        int next_i = tnxt_[i];

        DelArcL(SrcHead{this}, snxt_, spre_, a.src, i);
        DelArcL(DstHead{this}, dnxt_, dpre_, a.dst, i);
        DelArcL(TimeHead{this}, tnxt_, tpre_, a.t, i);
        if (CUpd(a.src, a.dst)) {
          VUpd(a.src);
          VUpd(a.dst);
        }
        i = next_i;
      }
      ht_.erase(t);
      int prev_tail = tspre_[tail_];
      ts_to_pos_.erase(t);
      tail_ = prev_tail;
      if (tail_ >= 0) tsnxt_[tail_] = -1;
      else head_ = -1;
    }
  }

  // Peel all vertices with degree < k.
  void Decomp(int k) {
    while (!Hv_.empty() && Hv_.begin()->first < k) {
      auto top = *Hv_.begin();
      Hv_.erase(Hv_.begin());
      int v = top.second;
      Mv_.erase(v);

      std::unordered_set<int> nbr;
      // Walk arcs with src=v.
      int i = hs_[v];
      while (i >= 0) {
        int id = telarc_[i];
        const auto& a = arcs_[id];
        int next_i = snxt_[i];

        DelArcL(SrcHead{this}, snxt_, spre_, a.src, i);
        DelArcL(DstHead{this}, dnxt_, dpre_, a.dst, i);
        DelArcL(TimeHead{this}, tnxt_, tpre_, a.t, i);
        if (HtHead(a.t) == -1) {
          ht_.erase(a.t);
          DelT(a.t);
        }
        CUpd(a.src, a.dst);
        int u = (a.src == v) ? a.dst : a.src;
        nbr.insert(u);
        i = next_i;
      }
      // Walk arcs with dst=v.
      i = hd_[v];
      while (i >= 0) {
        int id = telarc_[i];
        const auto& a = arcs_[id];
        int next_i = dnxt_[i];

        DelArcL(SrcHead{this}, snxt_, spre_, a.src, i);
        DelArcL(DstHead{this}, dnxt_, dpre_, a.dst, i);
        DelArcL(TimeHead{this}, tnxt_, tpre_, a.t, i);
        if (HtHead(a.t) == -1) {
          ht_.erase(a.t);
          DelT(a.t);
        }
        CUpd(a.src, a.dst);
        int u = (a.src == v) ? a.dst : a.src;
        nbr.insert(u);
        i = next_i;
      }
      for (int u : nbr) VUpd(u);
    }
  }

  void TcdOp(int l, int r, int k) {
    Trunc(l, r);
    Decomp(k);
  }

  bool TelEmpty() const {
    return head_ == -1 || tail_ == -1 || tsarc_[head_] > tsarc_[tail_];
  }

  int TsHeadVal() const { return (head_ >= 0) ? tsarc_[head_] : 0; }
  int TsTailVal() const { return (tail_ >= 0) ? tsarc_[tail_] : 0; }

  // ---- Backup / restore (for the outer sweep loop) ------------------------

  void Bkp() {
    b_hs_ = hs_;
    b_hd_ = hd_;
    b_ht_ = ht_;
    b_spre_ = spre_; b_snxt_ = snxt_;
    b_dpre_ = dpre_; b_dnxt_ = dnxt_;
    b_tpre_ = tpre_; b_tnxt_ = tnxt_;
    b_telarc_ = telarc_;
    b_idx_ = idx_;

    b_head_ = head_;
    b_tail_ = tail_;
    b_tsarc_ = tsarc_;
    b_tsnxt_ = tsnxt_;
    b_tspre_ = tspre_;
    b_ts_to_pos_ = ts_to_pos_;
    b_idt_ = idt_;

    b_Mv_ = Mv_;
    b_Mc_ = Mc_;
    b_Hv_ = Hv_;
  }

  void Rst() {
    hs_ = b_hs_;
    hd_ = b_hd_;
    ht_ = b_ht_;
    spre_ = b_spre_; snxt_ = b_snxt_;
    dpre_ = b_dpre_; dnxt_ = b_dnxt_;
    tpre_ = b_tpre_; tnxt_ = b_tnxt_;
    telarc_ = b_telarc_;
    idx_ = b_idx_;

    head_ = b_head_;
    tail_ = b_tail_;
    tsarc_ = b_tsarc_;
    tsnxt_ = b_tsnxt_;
    tspre_ = b_tspre_;
    ts_to_pos_ = b_ts_to_pos_;
    idt_ = b_idt_;

    Mv_ = b_Mv_;
    Mc_ = b_Mc_;
    Hv_ = b_Hv_;
  }

  int HtHead(int t) const {
    auto it = ht_.find(t);
    return (it == ht_.end()) ? -1 : it->second;
  }

  // Head accessors that let DelArcL work with either vector or hashmap heads.
  struct SrcHead {
    TCDEngine* self;
    int Get(int v) const { return self->hs_[v]; }
    void Set(int v, int x) const { self->hs_[v] = x; }
  };
  struct DstHead {
    TCDEngine* self;
    int Get(int v) const { return self->hd_[v]; }
    void Set(int v, int x) const { self->hd_[v] = x; }
  };
  struct TimeHead {
    TCDEngine* self;
    int Get(int t) const { return self->HtHead(t); }
    void Set(int t, int x) const {
      if (x < 0) self->ht_.erase(t);
      else self->ht_[t] = x;
    }
  };

  // ---- Data members -------------------------------------------------------

  uintV n_;
  int32_t ts_start_, ts_end_;

  struct Arc { int src, dst, t; };
  std::vector<Arc> arcs_;

  std::vector<int> hs_, hd_;
  std::unordered_map<int, int> ht_;
  std::vector<int> spre_, snxt_, dpre_, dnxt_, tpre_, tnxt_, telarc_;
  int idx_ = 0;

  int head_ = -1, tail_ = -1;
  std::vector<int> tsarc_, tsnxt_, tspre_;
  std::unordered_map<int, int> ts_to_pos_;  // timestamp -> position in time-list
  int idt_ = 0;

  std::unordered_map<int, int> Mv_;
  std::unordered_map<std::pair<int, int>, int, detail::PairHash> Mc_;
  std::set<std::pair<int, int>> Hv_;

  // Backup copies for the inner-sweep restore.
  std::vector<int> b_hs_, b_hd_;
  std::unordered_map<int, int> b_ht_;
  std::vector<int> b_spre_, b_snxt_, b_dpre_, b_dnxt_, b_tpre_, b_tnxt_, b_telarc_;
  int b_idx_ = 0;
  int b_head_ = -1, b_tail_ = -1;
  std::vector<int> b_tsarc_, b_tsnxt_, b_tspre_;
  std::unordered_map<int, int> b_ts_to_pos_;
  int b_idt_ = 0;
  std::unordered_map<int, int> b_Mv_;
  std::unordered_map<std::pair<int, int>, int, detail::PairHash> b_Mc_;
  std::set<std::pair<int, int>> b_Hv_;

  long long cells_ = 0, sqz_ = 0, rlc_ = 0, tag_ = 0, por_ = 0, pou_ = 0, pol_ = 0;
};

}  // namespace tcd
