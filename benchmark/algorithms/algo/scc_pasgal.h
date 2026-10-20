#pragma once

// PASGAL SCC (ucrparlay/PASGAL src/SCC/{scc,reach,multi_reach,resizable_table}.h)
// ported to this repo's scc_detail::DirectedCSR. Algorithm identical to
// PASGAL:
//   1. trim1: vertices with zero in- or out-degree become singleton SCCs;
//   2. scc_first: one (or two, if the first SCC is tiny) single-source
//      forward+backward reachability rounds from a random pivot, using the
//      direction-optimizing REACH engine (hashbag sparse frontier + local
//      queues, dense pull via the transpose);
//   3. remaining vertices are processed in geometrically growing batches
//      (step *= 1.5): a multi-source reach in both directions writes
//      (vertex, source-label) pairs into open-addressing hash tables; the
//      intersection of forward/backward tables settles SCCs, the union
//      refines labels for later batches.
// Differences from the PASGAL source: edges are plain uintV (no .v), debug
// printf/timers are stripped, the batch loop condition is `start < n_remain`
// (PASGAL's `end < n_remain` skips the tail batch when n_remain <= 2), and
// the sampling hash / table hash use parlay::hash64 explicitly.
//
// Labels: label[v] settles to (component-label | TOP_BIT). Distinct settled
// label values == distinct SCCs (see CountSCCLabels).

#include <cmath>
#include <limits>
#include <utility>

#include "algorithms/algo/scc.h"  // scc_detail::DirectedCSR
#include "algorithms/bench_common.h"
#include "hashbag.h"

namespace scc_detail {
  struct DirectedCSR {
    uintV n;
    size_t m;
    parlay::sequence<size_t> out_offsets;
    parlay::sequence<uintV> out_edges;
    parlay::sequence<size_t> in_offsets;
    parlay::sequence<uintV> in_edges;
  };
  template <class GraphT, class EdgeT, class PredT>
  DirectedCSR BuildDirectedCSR(
      const GraphT& G,
      const std::vector<PredT>& preds,
      double* forward_extract_s = nullptr,
      double* transpose_s = nullptr) {

    if (forward_extract_s) *forward_extract_s = 0.0;
    if (transpose_s) *transpose_s = 0.0;
    DirectedCSR H;
    H.n = G.num_vertices();
    H.m = 0;

    if (H.n == 0) {
      H.out_offsets = parlay::sequence<size_t>(1, 0);
      H.in_offsets = parlay::sequence<size_t>(1, 0);
      return H;
    }

    // TemporalGraph::extract_graph handles timestamp windows and the
    // container-specific fast path for interval Cover(t) where available.
    // ----------------------------------------------------
    // Stage 1: Forward CSR extraction (excluded from SCC).
    // ----------------------------------------------------

    auto extract_t0 = Clock::now();

    auto extracted = G.extract_graph(preds);

    H.n = extracted.n;
    H.m = extracted.m();
    H.out_offsets = std::move(extracted.offsets);
    H.out_edges = std::move(extracted.edges);

    auto extract_t1 = Clock::now();

    if (forward_extract_s) {
      *forward_extract_s =
          SecondsSince(extract_t0, extract_t1);
    }

    // ----------------------------------------------------
    // Stage 2: Transpose CSR construction (charged to SCC).
    // ----------------------------------------------------

    auto transpose_t0 = Clock::now();

    // Count in-degrees directly from the flattened extracted edge array.
    // Reuse this buffer as atomic insertion cursors in the second pass.
    parlay::sequence<size_t> in_degree(H.n, 0);
    parlay::parallel_for(0, H.m, [&](size_t j) {
      const uintV v = H.out_edges[j];
      __atomic_fetch_add(&in_degree[v], size_t{1}, __ATOMIC_RELAXED);
    }, 2048);

    {
      auto scan_result = parlay::scan(in_degree);
      const auto& prefix = scan_result.first;
      H.in_offsets = parlay::sequence<size_t>::uninitialized(
          static_cast<size_t>(H.n) + 1);
      parlay::parallel_for(0, static_cast<size_t>(H.n), [&](size_t u) {
        H.in_offsets[u] = prefix[u];
        in_degree[u] = prefix[u];  // atomic insertion cursor for vertex u
      });
      H.in_offsets[H.n] = scan_result.second;
    }  // Release the temporary scan buffer before allocating in_edges.
    H.in_edges = parlay::sequence<uintV>::uninitialized(H.m);

    // Balance work by edge blocks instead of vertices. A single high-degree
    // vertex can span multiple blocks and be processed by multiple workers.
    constexpr size_t kEdgeBlock = 1 << 15;
    const size_t n_blocks = (H.m / kEdgeBlock) + (H.m % kEdgeBlock != 0);
    parlay::parallel_for(0, n_blocks, [&](size_t block) {
      const size_t begin = block * kEdgeBlock;
      const size_t end = std::min(begin + kEdgeBlock, H.m);
      const auto first_larger = std::upper_bound(
          H.out_offsets.begin(), H.out_offsets.end(), begin);
      size_t u = static_cast<size_t>(first_larger - H.out_offsets.begin()) - 1;
      size_t pos = begin;
      while (pos < end) {
        // Skip any vertices whose out-degree is zero.
        while (H.out_offsets[u + 1] <= pos) ++u;
        const size_t stop = std::min(end, H.out_offsets[u + 1]);
        for (size_t j = pos; j < stop; ++j) {
          const uintV v = H.out_edges[j];
          const size_t dst = __atomic_fetch_add(
              &in_degree[v], size_t{1}, __ATOMIC_RELAXED);
          H.in_edges[dst] = static_cast<uintV>(u);
        }
        pos = stop;
        ++u;
      }
    }, 1);

    auto transpose_t1 = Clock::now();

    if (transpose_s) {
      *transpose_s =
          SecondsSince(transpose_t0, transpose_t1);
    }

    return H;
  }
}

namespace scc_pasgal {

using NodeId = uintV;
using EdgeId = size_t;
using LabelT = size_t;

// Lightweight CSR view over one direction of scc_detail::DirectedCSR.
struct GraphView {
  uintV n;
  size_t m;
  const parlay::sequence<size_t>& offsets;
  const parlay::sequence<uintV>& edges;
};

inline GraphView OutView(const scc_detail::DirectedCSR& H) {
  return GraphView{H.n, H.m, H.out_offsets, H.out_edges};
}
inline GraphView InView(const scc_detail::DirectedCSR& H) {
  return GraphView{H.n, H.m, H.in_offsets, H.in_edges};
}

// --------------------------------------------------------------------------
// Open-addressing (key, value) multi-map (PASGAL resizable_table.h, PBBS
// lineage). Multiple values per key live in the probe chain; insert dedups
// exact (key, value) pairs. On overflow `overfull` is raised and the caller
// restarts with a 4x table (multi_reach_safe).
// --------------------------------------------------------------------------
template <typename K>
struct iter_k {
  K k;
  unsigned long i;
  size_t num_prob;
};

struct HashNodeId {
  size_t operator()(NodeId k) const { return (size_t)parlay::hash64((uint64_t)k); }
};

template <typename K, typename V, typename Hash = HashNodeId>
struct hash_table {
 private:
  static constexpr size_t kCacheLineSz = 128;

 public:
  using KV = std::pair<K, V>;
  using index = unsigned long;
  size_t m;
  size_t mask;
  KV empty;
  Hash hash;
  parlay::sequence<KV> H;
  parlay::sequence<size_t> cts;
  size_t ne;
  bool overfull;

  index first_index(K k) { return hash(k) & mask; }
  index next_index(index h) { return (h + 1) & mask; }
  bool equal(KV a, KV b) { return a.first == b.first && a.second == b.second; }

  hash_table(size_t size, KV _empty, Hash&& _hash = {})
      : m((size_t)1 << parlay::log2_up(std::max<size_t>(size, 2))),
        mask(m - 1),
        empty(_empty),
        hash(_hash),
        ne(0),
        overfull(false) {
    H = parlay::sequence<KV>::uninitialized(m);
    size_t workers = parlay::num_workers();
    cts = parlay::sequence<size_t>::uninitialized(kCacheLineSz * workers);
    parlay::parallel_for(0, m, [&](size_t i) { H[i] = empty; });
    for (size_t i = 0; i < workers; i++) {
      cts[i * kCacheLineSz] = 0;
    }
  }

  void double_size() {
    m = 4 * m;
    mask = m - 1;
    size();
    ne = 0;
    H = parlay::sequence<KV>::uninitialized(m);
    parlay::parallel_for(0, m, [&](size_t i) { H[i] = empty; });
    overfull = false;
  }

  size_t size() {
    for (size_t i = 0; i < parlay::num_workers(); i++) {
      ne += cts[i * kCacheLineSz];
      cts[i * kCacheLineSz] = 0;
    }
    if (ne >= m) overfull = true;
    return ne;
  }

  bool insert(const K& k, const V& v) {
    KV kv = std::make_pair(k, v);
    index i = first_index(k);
    for (size_t count = 0; count < 2000; count++) {
      if (equal(H[i], empty) && atomic_compare_and_swap(&H[i], empty, kv)) {
        cts[parlay::worker_id() * kCacheLineSz]++;
        return true;
      }
      if (equal(H[i], kv)) return false;
      i = next_index(i);
    }
    overfull = true;
    return false;
  }

  bool contain(const KV kv) {
    index i = first_index(kv.first);
    while (true) {
      if (equal(H[i], empty)) return false;
      if (equal(H[i], kv)) return true;
      i = next_index(i);
    }
  }

  template <class F>
  void map(F& f) {
    parlay::parallel_for(0, m, [&](size_t i) {
      if (!equal(H[i], empty)) f(H[i]);
    });
  }

  bool init_iter(iter_k<K>& iter) {
    index i = first_index(iter.k);
    while (true) {
      if (equal(H[i], empty)) return false;
      if (H[i].first == iter.k) {
        iter.num_prob = 0;
        iter.i = i;
        return true;
      }
      i = next_index(i);
    }
  }

  bool has_next(iter_k<K>& iter) {
    while (iter.num_prob < m) {
      iter.i = next_index(iter.i);
      iter.num_prob++;
      if (equal(H[iter.i], empty)) return false;
      if (H[iter.i].first == iter.k) return true;
    }
    return false;
  }

  V get(iter_k<K>& iter) { return H[iter.i].second; }
};

// --------------------------------------------------------------------------
// Single-source reachability (PASGAL reach.h): sparse rounds push over G
// with per-task local queues + hashbag frontier; dense rounds pull over the
// transpose GT.
// --------------------------------------------------------------------------
class REACH {
  static constexpr size_t LOCAL_QUEUE_SIZE = 512;
  static constexpr size_t BLOCK_SIZE = 1024;

  hashbag<NodeId> bag;
  parlay::sequence<NodeId> frontier;
  parlay::sequence<bool> dense_frontier;
  NodeId n_frontier;

 public:
  size_t num_round;
  REACH() = delete;
  explicit REACH(size_t n) : bag(std::max<size_t>(n, 1)) {
    frontier = parlay::sequence<NodeId>::uninitialized(n);
    dense_frontier = parlay::sequence<bool>::uninitialized(n);
  }

  size_t sparse_visit(const GraphView& G, parlay::sequence<bool>& vist) {
    parlay::parallel_for(
        0, n_frontier,
        [&](size_t i) {
          NodeId f = frontier[i];
          size_t f_visit = 0;
          size_t deg_f = G.offsets[f + 1] - G.offsets[f];
          if ((deg_f < LOCAL_QUEUE_SIZE) && (deg_f > 0) &&
              (f_visit < LOCAL_QUEUE_SIZE)) {
            NodeId Q[LOCAL_QUEUE_SIZE];
            size_t head = 0, tail = 0;
            Q[tail++] = f;
            while (head < tail && tail < LOCAL_QUEUE_SIZE) {
              NodeId u = Q[head++];
              size_t deg_u = G.offsets[u + 1] - G.offsets[u];
              if (deg_u > LOCAL_QUEUE_SIZE) {
                bag.insert(u);
                break;
              }
              for (size_t j = G.offsets[u]; j < G.offsets[u + 1]; j++) {
                NodeId v = G.edges[j];
                if (!vist[v] && compare_and_swap(&vist[v], false, true)) {
                  f_visit++;
                  if (f_visit < LOCAL_QUEUE_SIZE) {
                    Q[tail++] = v;
                  } else {
                    bag.insert(v);
                  }
                }
              }
            }
            for (size_t j = head; j < tail; j++) {
              bag.insert(Q[j]);
            }
          } else if (deg_f > 0) {
            parlay::parallel_for(
                G.offsets[f], G.offsets[f + 1],
                [&](size_t j) {
                  NodeId v = G.edges[j];
                  if (!vist[v] && compare_and_swap(&vist[v], false, true)) {
                    bag.insert(v);
                  }
                },
                BLOCK_SIZE);
          }
        },
        1);
    return bag.pack_into(parlay::make_slice(frontier));
  }

  size_t dense_visit(const GraphView& GT, parlay::sequence<bool>& vist) {
    parlay::parallel_for(
        0, GT.n,
        [&](size_t i) {
          if (vist[i] == false) {
            dense_frontier[i] = false;
            for (size_t j = GT.offsets[i]; j < GT.offsets[i + 1]; j++) {
              NodeId ngb = GT.edges[j];
              if (vist[ngb]) {
                vist[i] = true;
                dense_frontier[i] = true;
                break;
              }
            }
          } else {
            dense_frontier[i] = false;
          }
        },
        BLOCK_SIZE);
    return parlay::count(parlay::make_slice(dense_frontier), true);
  }

  void reach(NodeId source, const GraphView& G, const GraphView& GT,
             parlay::sequence<bool>& visit) {
    parlay::parallel_for(0, G.n, [&](size_t i) { visit[i] = false; });
    n_frontier = 0;
    frontier[n_frontier++] = source;
    visit[source] = true;
    bool is_sparse = true;
    num_round = 0;
    while (n_frontier > 0) {
      num_round++;
      if (is_sparse) {
        auto n_edges = parlay::reduce(
            parlay::delayed_map(frontier.cut(0, n_frontier), [&](NodeId i) {
              return G.offsets[i + 1] - G.offsets[i];
            }));
        if ((n_frontier + n_edges) > G.m / 10) {
          parlay::parallel_for(0, G.n,
                               [&](size_t i) { dense_frontier[i] = false; });
          parlay::for_each(frontier.cut(0, n_frontier),
                           [&](NodeId v) { dense_frontier[v] = true; });
          is_sparse = false;
        }
      } else {
        if (n_frontier > G.n / 20) {
          is_sparse = false;
        } else {
          auto identity = [](size_t i) -> NodeId { return (NodeId)i; };
          parlay::pack_into_uninitialized(
              parlay::delayed_tabulate(G.n, identity), dense_frontier,
              frontier);
          is_sparse = true;
        }
      }
      n_frontier =
          is_sparse ? sparse_visit(G, visit) : dense_visit(GT, visit);
    }
  }
};

// --------------------------------------------------------------------------
// Multi-source reachability (PASGAL multi_reach.h): propagates source labels
// through the hash table; restarts with a 4x table on overflow.
// --------------------------------------------------------------------------
class MULTI_REACH {
  static constexpr size_t LOCAL_QUEUE_SIZE = 512;

  hashbag<NodeId> bag;
  parlay::sequence<NodeId> frontier;
  parlay::sequence<bool> bits;
  NodeId n_frontier;
  size_t n, m;

 public:
  size_t r;  // number of rounds
  MULTI_REACH() = delete;
  MULTI_REACH(size_t _n, size_t _m)
      : bag(std::max<size_t>(_n, 1)), n(_n), m(_m) {
    frontier = parlay::sequence<NodeId>::uninitialized(n);
    bits = parlay::sequence<bool>(m, false);
  }

  bool multi_reach(const GraphView& G, parlay::sequence<LabelT>& label,
                   parlay::sequence<NodeId>& sources,
                   hash_table<NodeId, NodeId>& table, LabelT l) {
    n_frontier = (NodeId)sources.size();
    parlay::parallel_for(0, n_frontier, [&](size_t i) {
      frontier[i] = sources[i];
      table.insert(frontier[i], (NodeId)(l + i));
    });
    auto propagate = [&](NodeId u, NodeId v) {
      bool label_changed = false;
      size_t num_pairs = 0;
      iter_k<NodeId> u_iter = {u, 0, 0};
      if (table.init_iter(u_iter)) {
        while (true) {
          NodeId u_label = table.get(u_iter);
          label_changed |= table.insert(v, u_label);
          if (table.overfull) {
            return std::pair(false, (size_t)LOCAL_QUEUE_SIZE);
          }
          num_pairs++;
          if (!table.has_next(u_iter)) break;
        }
      }
      return std::pair(label_changed, num_pairs);
    };
    r = 0;
    while (n_frontier > 0) {
      r++;
      parlay::parallel_for(
          0, n_frontier,
          [&](size_t i) {
            NodeId f = frontier[i];
            EdgeId deg_f = G.offsets[f + 1] - G.offsets[f];
            if (deg_f > LOCAL_QUEUE_SIZE) {
              parlay::for_each(
                  G.edges.cut(G.offsets[f], G.offsets[f + 1]), [&](NodeId v) {
                    if (label[v] == label[f]) {
                      bool suc = (r == 1) ? table.insert(v, (NodeId)(l + i))
                                          : propagate(f, v).first;
                      if (suc && compare_and_swap(&bits[v], false, true)) {
                        bag.insert(v);
                      }
                    }
                  });
            } else {
              NodeId Q[LOCAL_QUEUE_SIZE];
              NodeId head = 0;
              NodeId tail = 0;
              Q[tail++] = f;
              size_t f_visit = 0;
              while (head < tail && f_visit < LOCAL_QUEUE_SIZE) {
                NodeId u = Q[head];
                EdgeId deg_u = G.offsets[u + 1] - G.offsets[u];
                if (deg_u > LOCAL_QUEUE_SIZE) break;
                head++;
                for (size_t j = G.offsets[u]; j < G.offsets[u + 1]; j++) {
                  NodeId v = G.edges[j];
                  if (label[u] == label[v]) {
                    bool suc = false;
                    if (r == 1) {
                      suc = table.insert(v, (NodeId)(l + i));
                      f_visit++;
                    } else {
                      auto ans = propagate(u, v);
                      suc = ans.first;
                      f_visit += ans.second;
                    }
                    if (suc) {
                      if (f_visit < LOCAL_QUEUE_SIZE) {
                        Q[tail++] = v;
                      } else {
                        if (compare_and_swap(&bits[v], false, true)) {
                          bag.insert(v);
                        }
                      }
                    }
                  }
                }
              }
              for (NodeId k = head; k < tail; k++) {
                if (compare_and_swap(&bits[Q[k]], false, true)) {
                  bag.insert(Q[k]);
                }
              }
            }
          },
          1);
      if (table.overfull) return false;
      n_frontier = (NodeId)bag.pack_into(parlay::make_slice(frontier));
      parlay::for_each(frontier.cut(0, n_frontier),
                       [&](NodeId v) { bits[v] = false; });
    }
    return true;
  }

  int multi_reach_safe(const GraphView& G, parlay::sequence<LabelT>& label,
                       parlay::sequence<NodeId>& sources,
                       hash_table<NodeId, NodeId>& table, LabelT l) {
    int round = 0;
    while (true) {
      bool succeed = multi_reach(G, label, sources, table, l);
      if (succeed) break;
      parlay::parallel_for(0, G.n, [&](size_t i) { bits[i] = false; });
      table.double_size();
      round++;
    }
    return round;
  }
};

// --------------------------------------------------------------------------
// The SCC driver (PASGAL scc.h).
// --------------------------------------------------------------------------
class SCC {
 public:
  static constexpr NodeId UINT_N_MAX = std::numeric_limits<NodeId>::max();
  // If top_bit is set, the vertex is settled (SCC finalized).
  static constexpr size_t TOP_BIT = size_t(UINT_N_MAX) + 1;
  static constexpr size_t VAL_MASK = UINT_N_MAX;

 private:
  using KV = std::pair<NodeId, NodeId>;
  static constexpr KV EMPTY = KV(UINT_N_MAX, UINT_N_MAX);

  const GraphView& G;
  const GraphView& GT;
  LabelT label_offset;

 public:
  SCC() = delete;
  SCC(const GraphView& _G, const GraphView& _GT)
      : G(_G), GT(_GT), label_offset(0) {}

  // Vertices with zero in- or out-degree are singleton SCCs.
  size_t trim1(parlay::sequence<LabelT>& label) {
    auto zeros = parlay::pack_index<NodeId>(parlay::tabulate(G.n, [&](size_t i) {
      return (G.offsets[i + 1] - G.offsets[i] == 0) ||
             (GT.offsets[i + 1] - GT.offsets[i] == 0);
    }));
    parlay::parallel_for(0, zeros.size(), [&](size_t i) {
      label[zeros[i]] = (size_t)i | TOP_BIT;
    });
    return zeros.size();
  }

  // Single random pivot: settle its SCC via forward+backward REACH.
  size_t scc_first(parlay::sequence<LabelT>& label) {
    auto identities =
        parlay::delayed_tabulate(G.n, [](size_t i) { return (NodeId)i; });
    auto non_zeros = parlay::filter(
        identities, [&](NodeId v) { return !(label[v] & TOP_BIT); });
    if (non_zeros.empty()) return 0;
    auto P = parlay::random_shuffle(non_zeros);
    NodeId source = P[0];
    REACH reach_solver(G.n);
    parlay::sequence<bool> forward_reach(G.n);
    parlay::sequence<bool> backward_reach(G.n);
    reach_solver.reach(source, G, GT, forward_reach);
    reach_solver.reach(source, GT, G, backward_reach);
    parlay::parallel_for(0, G.n, [&](size_t i) {
      if (forward_reach[i] && backward_reach[i]) {
        label[i] = label_offset | TOP_BIT;
      } else if (!(TOP_BIT & label[i]) &&
                 (forward_reach[i] || backward_reach[i])) {
        label[i] = label_offset;
      }
    });
    return parlay::reduce(parlay::tabulate<size_t>(G.n, [&](size_t i) {
      return (size_t)(forward_reach[i] && backward_reach[i]);
    }));
  }

  void scc(parlay::sequence<LabelT>& label) {
    parlay::parallel_for(0, G.n, [&](size_t i) { label[i] = 0; });
    label_offset = 0;
    size_t n_zeros = trim1(label);
    label_offset += n_zeros;
    size_t n_scc1 = scc_first(label);
    label_offset += 1;
    if (n_scc1 < G.n / 100000) {
      n_scc1 = scc_first(label);
      label_offset += 1;
    }
    auto P = parlay::random_permutation((NodeId)G.n);
    auto vertices = parlay::filter(
        P, [&](NodeId i) { return !(TOP_BIT & label[i]); });

    const float beta = 1.5;
    size_t step = 2;
    size_t start = 0;
    MULTI_REACH multi_reach_solver(G.n, G.n);
    size_t fwd_m = 1, bwd_m = 1;
    size_t n_remain = vertices.size();
    while (start < n_remain) {
      size_t end = std::min(start + step, n_remain);
      auto sources = parlay::filter(
          vertices.cut(start, end),
          [&](NodeId i) { return !(label[i] & TOP_BIT); });
      fwd_m = 2 * std::max((size_t)std::min((NodeId)std::ceil(0.3 * n_remain),
                                            (NodeId)6000000),
                           (size_t)(beta)*fwd_m);
      bwd_m = 2 * std::max((size_t)std::min((NodeId)std::ceil(0.3 * n_remain),
                                            (NodeId)6000000),
                           (size_t)(beta)*bwd_m);
      hash_table<NodeId, NodeId> fwd_table(fwd_m, EMPTY);
      hash_table<NodeId, NodeId> bwd_table(bwd_m, EMPTY);
      multi_reach_solver.multi_reach_safe(G, label, sources, fwd_table,
                                          label_offset);
      multi_reach_solver.multi_reach_safe(GT, label, sources, bwd_table,
                                          label_offset);

      fwd_m = fwd_table.size();
      bwd_m = bwd_table.size();

      auto& smaller_t = (fwd_m <= bwd_m) ? fwd_table : bwd_table;
      auto& larger_t = (fwd_m > bwd_m) ? fwd_table : bwd_table;

      auto intersection_f = [&](KV& kv) {
        NodeId key = kv.first;
        LabelT value = kv.second;
        if (larger_t.contain(kv)) {
          write_max(&label[key], value | TOP_BIT);
        } else {
          write_max(&label[key], value);
        }
      };
      smaller_t.map(intersection_f);

      auto set_label = [&](KV& kv) {
        write_max(&label[kv.first], (LabelT)kv.second);
      };
      larger_t.map(set_label);

      label_offset += sources.size();
      start = end;
      step = (size_t)std::floor(beta * step);
    }
  }
};

struct SCCStats {
  size_t num_scc;
  size_t largest_scc;
};

// PASGAL SCC::status(), returning the counts instead of printing.
inline SCCStats CountSCCLabels(const parlay::sequence<LabelT>& label) {
  const size_t n = label.size();
  if (n == 0) return {0, 0};
  auto sorted = parlay::sort(label);
  auto flag = parlay::tabulate(n, [&](size_t i) {
    return i == 0 || sorted[i] != sorted[i - 1];
  });
  auto index = parlay::pack_index(flag);
  const size_t num_scc = index.size();
  index.push_back(n);
  auto sizes = parlay::delayed_tabulate(
      num_scc, [&](size_t i) { return index[i + 1] - index[i]; });
  size_t largest = num_scc ? *parlay::max_element(sizes) : 0;
  return {num_scc, largest};
}

// Convenience wrapper: run the full PASGAL SCC on a prebuilt directed CSR.
inline parlay::sequence<LabelT> RunPasgalSCC(const scc_detail::DirectedCSR& H) {
  GraphView Gv = OutView(H);
  GraphView GTv = InView(H);
  SCC solver(Gv, GTv);
  parlay::sequence<LabelT> label(H.n);
  if (H.n > 0) solver.scc(label);
  return label;
}

}  // namespace scc_pasgal
