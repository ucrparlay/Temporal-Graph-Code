#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <utility>
#include <vector>

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
// CCResult (shared result struct) lives in cc.h; both cc and scc report
// through it so run_benchmarks can include test_cc.h and test_scc.h together.
#include "algorithms/algo/cc.h"

namespace scc_detail {

struct DirectedCSR {
  uintV n;
  size_t m;
  parlay::sequence<size_t> out_offsets;
  parlay::sequence<uintV> out_edges;
  parlay::sequence<size_t> in_offsets;
  parlay::sequence<uintV> in_edges;
};

inline std::pair<size_t, size_t> CountComponents(
    const parlay::sequence<uintV>& ids) {
  if (ids.empty()) return {0, 0};

  auto comp_count = parlay::histogram_by_key(
      parlay::tabulate<uintV>(ids.size(), [&](size_t i) {
        return ids[i];
      }));

  size_t largest = 0;
  for (auto& [id, cnt] : comp_count) {
    largest = std::max(largest, (size_t)cnt);
  }

  return {comp_count.size(), largest};
}

// ----------------------------------------------------------------------
// Build predicate-filtered directed CSR + reverse CSR.
// ----------------------------------------------------------------------
template <class GraphT, class EdgeT, class PredT>
DirectedCSR BuildFilteredDirectedCSR(const GraphT& G,
                                     const std::vector<PredT>& preds) {
  const uintV n = G.num_vertices();

  DirectedCSR H;
  H.n = n;

  VertexSet all = AllVertices(n);

  std::vector<std::atomic<size_t>> out_deg(n);
  std::vector<std::atomic<size_t>> in_deg(n);

  parlay::parallel_for(0, n, [&](size_t i) {
    out_deg[i].store(0, std::memory_order_relaxed);
    in_deg[i].store(0, std::memory_order_relaxed);
  });

  // Pass 1: count degrees.
  G.vertex_map(all, [&](uintV u) {
    auto edges = G.get_edges(u, preds);

    G.edge_map(edges, [&](const EdgeT& e) {
      const uintV v = e.v;
      if (v < n) {
        out_deg[u].fetch_add(1, std::memory_order_relaxed);
        in_deg[v].fetch_add(1, std::memory_order_relaxed);
      }
      return 0;
    });

    return 0;
  });

  H.out_offsets = parlay::sequence<size_t>(n + 1);
  H.in_offsets = parlay::sequence<size_t>(n + 1);

  H.out_offsets[0] = 0;
  H.in_offsets[0] = 0;

  for (uintV i = 0; i < n; ++i) {
    H.out_offsets[i + 1] =
        H.out_offsets[i] + out_deg[i].load(std::memory_order_relaxed);
    H.in_offsets[i + 1] =
        H.in_offsets[i] + in_deg[i].load(std::memory_order_relaxed);
  }

  H.m = H.out_offsets[n];

  H.out_edges = parlay::sequence<uintV>(H.m);
  H.in_edges = parlay::sequence<uintV>(H.m);

  std::vector<std::atomic<size_t>> out_pos(n);
  std::vector<std::atomic<size_t>> in_pos(n);

  parlay::parallel_for(0, n, [&](size_t i) {
    out_pos[i].store(0, std::memory_order_relaxed);
    in_pos[i].store(0, std::memory_order_relaxed);
  });

  // Pass 2: fill CSR and reverse CSR.
  G.vertex_map(all, [&](uintV u) {
    auto edges = G.get_edges(u, preds);

    G.edge_map(edges, [&](const EdgeT& e) {
      const uintV v = e.v;
      if (v < n) {
        const size_t out_i =
            H.out_offsets[u] +
            out_pos[u].fetch_add(1, std::memory_order_relaxed);

        const size_t in_i =
            H.in_offsets[v] +
            in_pos[v].fetch_add(1, std::memory_order_relaxed);

        H.out_edges[out_i] = v;
        H.in_edges[in_i] = u;
      }
      return 0;
    });

    return 0;
  });

  return H;
}

// ----------------------------------------------------------------------
// Utility.
// ----------------------------------------------------------------------
inline size_t OutDegree(const DirectedCSR& H, uintV v) {
  return H.out_offsets[v + 1] - H.out_offsets[v];
}

inline size_t InDegree(const DirectedCSR& H, uintV v) {
  return H.in_offsets[v + 1] - H.in_offsets[v];
}

inline int LowestBitIndex(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
  return __builtin_ctzll(x);
#else
  int r = 0;
  while (((x >> r) & 1ULL) == 0) ++r;
  return r;
#endif
}

// Faster than the previous fully sequential prefix over all elements.
// It does a two-level block prefix sum.
template <class T>
inline parlay::sequence<T> PackByFlagT(const parlay::sequence<T>& xs,
                                       const parlay::sequence<char>& keep) {
  const size_t n = xs.size();
  if (n == 0) return {};

  constexpr size_t BLOCK = 2048;
  const size_t num_blocks = (n + BLOCK - 1) / BLOCK;

  parlay::sequence<size_t> block_counts(num_blocks);

  parlay::parallel_for(0, num_blocks, [&](size_t b) {
    const size_t start = b * BLOCK;
    const size_t end = std::min(n, start + BLOCK);

    size_t cnt = 0;
    for (size_t i = start; i < end; ++i) {
      cnt += keep[i] ? 1 : 0;
    }

    block_counts[b] = cnt;
  });

  parlay::sequence<size_t> block_offsets(num_blocks + 1);
  block_offsets[0] = 0;

  for (size_t b = 0; b < num_blocks; ++b) {
    block_offsets[b + 1] = block_offsets[b] + block_counts[b];
  }

  parlay::sequence<T> out(block_offsets[num_blocks]);

  parlay::parallel_for(0, num_blocks, [&](size_t b) {
    const size_t start = b * BLOCK;
    const size_t end = std::min(n, start + BLOCK);

    size_t pos = block_offsets[b];

    for (size_t i = start; i < end; ++i) {
      if (keep[i]) {
        out[pos++] = xs[i];
      }
    }
  });

  return out;
}

inline parlay::sequence<uintV> PackVerticesByFlag(
    const parlay::sequence<uintV>& xs,
    const parlay::sequence<char>& keep) {
  return PackByFlagT<uintV>(xs, keep);
}

// ----------------------------------------------------------------------
// Batched reachability SCC state.
// ----------------------------------------------------------------------
struct BatchedSCCState {
  std::vector<std::atomic<uint32_t>> allowed;
  std::vector<std::atomic<uint64_t>> fmask;
  std::vector<std::atomic<uint64_t>> bmask;

  std::atomic<uint32_t> next_stamp;
  std::atomic<int> recursive_calls;

  explicit BatchedSCCState(size_t n)
      : allowed(n),
        fmask(n),
        bmask(n),
        next_stamp(1),
        recursive_calls(0) {
    parlay::parallel_for(0, n, [&](size_t i) {
      allowed[i].store(0, std::memory_order_relaxed);
      fmask[i].store(0, std::memory_order_relaxed);
      bmask[i].store(0, std::memory_order_relaxed);
    });
  }

  uint32_t NewStamp() {
    return next_stamp.fetch_add(1, std::memory_order_relaxed);
  }
};

inline void MarkAllowed(const parlay::sequence<uintV>& verts,
                        BatchedSCCState& state,
                        uint32_t stamp) {
  parlay::parallel_for(0, verts.size(), [&](size_t i) {
    state.allowed[verts[i]].store(stamp, std::memory_order_relaxed);
  });
}

inline void ResetMasks(const parlay::sequence<uintV>& verts,
                       BatchedSCCState& state) {
  parlay::parallel_for(0, verts.size(), [&](size_t i) {
    const uintV v = verts[i];
    state.fmask[v].store(0, std::memory_order_relaxed);
    state.bmask[v].store(0, std::memory_order_relaxed);
  });
}

inline bool HasOutNeighborInSubgraph(
    const DirectedCSR& H,
    const std::vector<std::atomic<uint32_t>>& allowed,
    uint32_t allow_stamp,
    uintV u) {
  for (size_t i = H.out_offsets[u]; i < H.out_offsets[u + 1]; ++i) {
    const uintV v = H.out_edges[i];
    if (allowed[v].load(std::memory_order_relaxed) == allow_stamp) {
      return true;
    }
  }
  return false;
}

inline bool HasInNeighborInSubgraph(
    const DirectedCSR& H,
    const std::vector<std::atomic<uint32_t>>& allowed,
    uint32_t allow_stamp,
    uintV u) {
  for (size_t i = H.in_offsets[u]; i < H.in_offsets[u + 1]; ++i) {
    const uintV v = H.in_edges[i];
    if (allowed[v].load(std::memory_order_relaxed) == allow_stamp) {
      return true;
    }
  }
  return false;
}

// One light trimming round.
// Unlike the previous version, this is not repeated many times.
inline parlay::sequence<uintV> TrimOneRound(
    const DirectedCSR& H,
    parlay::sequence<uintV> verts,
    parlay::sequence<uintV>& comp,
    BatchedSCCState& state) {
  if (verts.empty()) return verts;

  const uint32_t allow_stamp = state.NewStamp();
  MarkAllowed(verts, state, allow_stamp);

  parlay::sequence<char> keep(verts.size());

  parlay::parallel_for(0, verts.size(), [&](size_t i) {
    const uintV u = verts[i];

    const bool has_out =
        HasOutNeighborInSubgraph(H, state.allowed, allow_stamp, u);
    const bool has_in =
        HasInNeighborInSubgraph(H, state.allowed, allow_stamp, u);

    if (has_out && has_in) {
      keep[i] = 1;
    } else {
      keep[i] = 0;
      comp[u] = u;
    }
  });

  return PackVerticesByFlag(verts, keep);
}

// ----------------------------------------------------------------------
// Pivot selection.
// Pick several high-degree centers from a sample of the active subgraph.
// ----------------------------------------------------------------------
inline size_t ChooseBatchSize(size_t n) {
  if (n < (1ULL << 12)) return 1;
  if (n < (1ULL << 16)) return 4;
  if (n < (1ULL << 20)) return 8;
  return 16;
}

inline parlay::sequence<uintV> ChooseCenters(
    const DirectedCSR& H,
    const parlay::sequence<uintV>& verts) {
  const size_t n = verts.size();
  if (n == 0) return {};

  const size_t target = std::min<size_t>(ChooseBatchSize(n), n);

  if (target == 1) {
    parlay::sequence<uintV> centers(1);
    centers[0] = verts[n / 2];
    return centers;
  }

  const size_t sample_count = std::min<size_t>(n, 4096);
  const size_t step = std::max<size_t>(1, n / sample_count);

  std::vector<std::pair<size_t, uintV>> cand;
  cand.reserve(sample_count + 4);

  for (size_t i = 0; i < n; i += step) {
    const uintV v = verts[i];
    const size_t deg = OutDegree(H, v) + InDegree(H, v);
    cand.push_back({deg, v});
  }

  // Always include some deterministic positions.
  {
    const uintV a = verts[0];
    const uintV b = verts[n / 2];
    const uintV c = verts[n - 1];

    cand.push_back({OutDegree(H, a) + InDegree(H, a), a});
    cand.push_back({OutDegree(H, b) + InDegree(H, b), b});
    cand.push_back({OutDegree(H, c) + InDegree(H, c), c});
  }

  std::sort(cand.begin(), cand.end(),
            [](const auto& x, const auto& y) {
              if (x.first != y.first) return x.first > y.first;
              return x.second < y.second;
            });

  std::vector<uintV> chosen;
  chosen.reserve(target);

  for (auto [deg, v] : cand) {
    bool seen = false;
    for (uintV x : chosen) {
      if (x == v) {
        seen = true;
        break;
      }
    }

    if (!seen) {
      chosen.push_back(v);
      if (chosen.size() == target) break;
    }
  }

  if (chosen.empty()) chosen.push_back(verts[n / 2]);

  parlay::sequence<uintV> centers(chosen.size());
  for (size_t i = 0; i < chosen.size(); ++i) {
    centers[i] = chosen[i];
  }

  return centers;
}

// Multi-source reachability using one uint64_t mask per vertex.
// Each bit represents one source.
inline bool FetchOrMask(std::atomic<uint64_t>& x, uint64_t add) {
  const uint64_t old = x.fetch_or(add, std::memory_order_relaxed);
  return (add & ~old) != 0;
}

inline void MultiSourceReach(
    const DirectedCSR& H,
    const parlay::sequence<uintV>& centers,
    bool forward,
    uint32_t allow_stamp,
    BatchedSCCState& state) {
  if (centers.empty()) return;

  std::vector<std::atomic<uint64_t>>& masks =
      forward ? state.fmask : state.bmask;

  parlay::sequence<uintV> frontier(centers.size());

  parlay::parallel_for(0, centers.size(), [&](size_t i) {
    const uintV c = centers[i];
    const uint64_t bit = 1ULL << i;
    masks[c].fetch_or(bit, std::memory_order_relaxed);
    frontier[i] = c;
  });

  const auto& offsets = forward ? H.out_offsets : H.in_offsets;
  const auto& edges = forward ? H.out_edges : H.in_edges;

  constexpr size_t SMALL_EDGE_THRESHOLD = 8192;

  while (!frontier.empty()) {
    const size_t k = frontier.size();

    parlay::sequence<size_t> starts(k + 1);
    starts[0] = 0;

    for (size_t i = 0; i < k; ++i) {
      const uintV u = frontier[i];
      starts[i + 1] = starts[i] + offsets[u + 1] - offsets[u];
    }

    const size_t total_edges = starts[k];
    if (total_edges == 0) break;

    // Small-frontier fast path.
    // This avoids candidates/keep allocation for tiny BFS layers.
    if (total_edges <= SMALL_EDGE_THRESHOLD) {
      std::vector<uintV> next;
      next.reserve(total_edges);

      for (size_t i = 0; i < k; ++i) {
        const uintV u = frontier[i];
        const uint64_t mu = masks[u].load(std::memory_order_relaxed);
        if (mu == 0) continue;

        for (size_t j = offsets[u]; j < offsets[u + 1]; ++j) {
          const uintV v = edges[j];

          if (v >= H.n) continue;

          if (state.allowed[v].load(std::memory_order_relaxed) !=
              allow_stamp) {
            continue;
          }

          if (FetchOrMask(masks[v], mu)) {
            next.push_back(v);
          }
        }
      }

      frontier = parlay::sequence<uintV>(next.begin(), next.end());
      continue;
    }

    parlay::sequence<uintV> candidates(total_edges);
    parlay::sequence<char> keep(total_edges);

    parlay::parallel_for(0, k, [&](size_t i) {
      const uintV u = frontier[i];
      const uint64_t mu = masks[u].load(std::memory_order_relaxed);

      const size_t begin = offsets[u];
      const size_t end = offsets[u + 1];
      const size_t base = starts[i];

      for (size_t j = begin; j < end; ++j) {
        const size_t pos = base + (j - begin);
        const uintV v = edges[j];

        candidates[pos] = v;

        if (mu == 0 || v >= H.n) {
          keep[pos] = 0;
          continue;
        }

        if (state.allowed[v].load(std::memory_order_relaxed) !=
            allow_stamp) {
          keep[pos] = 0;
          continue;
        }

        keep[pos] = FetchOrMask(masks[v], mu) ? 1 : 0;
      }
    });

    frontier = PackVerticesByFlag(candidates, keep);
  }
}

// ----------------------------------------------------------------------
// Batch SCC split.
// For each active vertex, fmask[v] says which centers can reach v.
// bmask[v] says which centers v can reach.
// If fmask[v] & bmask[v] != 0, v belongs to the SCC of one center.
// Otherwise, vertices with the same (fmask, bmask) form valid subproblems.
// ----------------------------------------------------------------------
struct KeyVertex {
  uint64_t f;
  uint64_t b;
  uintV v;
};

inline bool KeyLess(const KeyVertex& x, const KeyVertex& y) {
  if (x.f != y.f) return x.f < y.f;
  if (x.b != y.b) return x.b < y.b;
  return x.v < y.v;
}

inline bool SameKey(const KeyVertex& x, const KeyVertex& y) {
  return x.f == y.f && x.b == y.b;
}

inline void SolveBatchedSCCRecursive(
    const DirectedCSR& H,
    parlay::sequence<uintV> verts,
    parlay::sequence<uintV>& comp,
    BatchedSCCState& state,
    size_t parallel_group_threshold = 1 << 16) {
  state.recursive_calls.fetch_add(1, std::memory_order_relaxed);

  if (verts.empty()) return;

  if (verts.size() == 1) {
    comp[verts[0]] = verts[0];
    return;
  }

  // Light trimming only on large subproblems.
  // Repeated trimming was too expensive in the previous version.
  if (verts.size() >= (1ULL << 18)) {
    verts = TrimOneRound(H, std::move(verts), comp, state);
    if (verts.empty()) return;

    if (verts.size() == 1) {
      comp[verts[0]] = verts[0];
      return;
    }
  }

  const uint32_t allow_stamp = state.NewStamp();
  MarkAllowed(verts, state, allow_stamp);
  ResetMasks(verts, state);

  auto centers = ChooseCenters(H, verts);

  parlay::par_do(
      [&]() {
        MultiSourceReach(H, centers, true, allow_stamp, state);
      },
      [&]() {
        MultiSourceReach(H, centers, false, allow_stamp, state);
      });

  parlay::sequence<char> remaining_flag(verts.size());

  parlay::parallel_for(0, verts.size(), [&](size_t i) {
    const uintV v = verts[i];

    const uint64_t f = state.fmask[v].load(std::memory_order_relaxed);
    const uint64_t b = state.bmask[v].load(std::memory_order_relaxed);
    const uint64_t both = f & b;

    if (both != 0) {
      const int bit = LowestBitIndex(both);
      comp[v] = centers[bit];
      remaining_flag[i] = 0;
    } else {
      remaining_flag[i] = 1;
    }
  });

  auto remaining = PackVerticesByFlag(verts, remaining_flag);

  if (remaining.empty()) return;

  if (remaining.size() == verts.size() && centers.size() == 1) {
    // Degenerate case: the pivot did not classify anything.
    // This should be rare, but without this guard a bad pivot could loop.
    //
    // Fall back to assigning one pivot singleton and recurse on the rest.
    const uintV pivot = centers[0];
    comp[pivot] = pivot;

    parlay::sequence<char> keep(remaining.size());

    parlay::parallel_for(0, remaining.size(), [&](size_t i) {
      keep[i] = (remaining[i] == pivot) ? 0 : 1;
    });

    auto next = PackVerticesByFlag(remaining, keep);
    SolveBatchedSCCRecursive(H, std::move(next), comp, state,
                             parallel_group_threshold);
    return;
  }

  // Build key-vertex array for remaining vertices.
  parlay::sequence<KeyVertex> kv(remaining.size());

  parlay::parallel_for(0, remaining.size(), [&](size_t i) {
    const uintV v = remaining[i];
    kv[i] = KeyVertex{
        state.fmask[v].load(std::memory_order_relaxed),
        state.bmask[v].load(std::memory_order_relaxed),
        v};
  });

  std::sort(kv.begin(), kv.end(), KeyLess);

  std::vector<std::pair<size_t, size_t>> groups;

  size_t start = 0;
  while (start < kv.size()) {
    size_t end = start + 1;
    while (end < kv.size() && SameKey(kv[start], kv[end])) {
      ++end;
    }

    groups.push_back({start, end});
    start = end;
  }

  auto solve_group = [&](size_t gi) {
    const size_t l = groups[gi].first;
    const size_t r = groups[gi].second;

    if (r <= l) return;

    if (r - l == 1) {
      comp[kv[l].v] = kv[l].v;
      return;
    }

    parlay::sequence<uintV> subverts(r - l);

    parlay::parallel_for(0, r - l, [&](size_t i) {
      subverts[i] = kv[l + i].v;
    });

    SolveBatchedSCCRecursive(H,
                             std::move(subverts),
                             comp,
                             state,
                             parallel_group_threshold);
  };

  if (remaining.size() >= parallel_group_threshold && groups.size() > 1) {
    parlay::parallel_for(0, groups.size(), [&](size_t gi) {
      solve_group(gi);
    });
  } else {
    for (size_t gi = 0; gi < groups.size(); ++gi) {
      solve_group(gi);
    }
  }
}

inline CCResult BatchedParallelSCCFromCSR(const DirectedCSR& H) {
  if (H.n == 0) return {{}, 0, 0, 0};

  auto comp = parlay::tabulate<uintV>(H.n, [](size_t) {
    return std::numeric_limits<uintV>::max();
  });

  BatchedSCCState state(H.n);

  auto all = parlay::tabulate<uintV>(H.n, [](size_t i) {
    return static_cast<uintV>(i);
  });

  SolveBatchedSCCRecursive(H, std::move(all), comp, state);

  auto [num_components, largest] = CountComponents(comp);

  return CCResult{
      std::move(comp),
      num_components,
      largest,
      state.recursive_calls.load(std::memory_order_relaxed)};
}

}  // namespace scc_detail

// temporal SCC.
template <class GraphT, class EdgeT, class PredT>
CCResult TemporalSCC_BatchedParallel(const GraphT& G,
                                     const std::vector<PredT>& preds) {
  auto H = scc_detail::BuildFilteredDirectedCSR<GraphT, EdgeT, PredT>(G, preds);
  return scc_detail::BatchedParallelSCCFromCSR(std::move(H));
}

// Keep Tarjan for correctness comparison only.
template <class GraphT, class EdgeT, class PredT>
CCResult TemporalSCC_Tarjan(const GraphT& G, const std::vector<PredT>& preds) {
  const uintV n = G.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  VertexSet all = AllVertices(n);

  parlay::sequence<parlay::sequence<uintV>> adj(n);

  G.vertex_map(all, [&](uintV u) {
    auto edges = G.get_edges(u, preds);

    std::vector<uintV> local;
    std::mutex local_lock;

    G.edge_map(edges, [&](const EdgeT& e) {
      uintV v = e.v;
      if (v < n) {
        std::lock_guard<std::mutex> guard(local_lock);
        local.push_back(v);
      }
      return 0;
    });

    adj[u] = parlay::sequence<uintV>(local.begin(), local.end());
    return 0;
  });

  const int64_t UNVISITED = -1;

  std::vector<int64_t> index(n, UNVISITED);
  std::vector<int64_t> lowlink(n, 0);
  std::vector<uintV> stack;
  std::vector<char> on_stack(n, 0);

  auto comp = parlay::tabulate<uintV>(n, [](size_t) {
    return std::numeric_limits<uintV>::max();
  });

  int64_t next_index = 0;
  uintV next_comp_id = 0;

  auto dfs = [&](auto&& self, uintV u) -> void {
    index[u] = next_index;
    lowlink[u] = next_index;
    next_index++;

    stack.push_back(u);
    on_stack[u] = 1;

    for (uintV v : adj[u]) {
      if (index[v] == UNVISITED) {
        self(self, v);
        lowlink[u] = std::min(lowlink[u], lowlink[v]);
      } else if (on_stack[v]) {
        lowlink[u] = std::min(lowlink[u], index[v]);
      }
    }

    if (lowlink[u] == index[u]) {
      while (true) {
        uintV v = stack.back();
        stack.pop_back();
        on_stack[v] = 0;

        comp[v] = next_comp_id;

        if (v == u) break;
      }
      next_comp_id++;
    }
  };

  for (uintV u = 0; u < n; ++u) {
    if (index[u] == UNVISITED) {
      dfs(dfs, u);
    }
  }

  auto [num_components, largest] = scc_detail::CountComponents(comp);

  return CCResult{std::move(comp), num_components, largest, 1};
}

template <class GraphT, class EdgeT, class PredT>
CCResult TemporalSCC(const GraphT& G, const std::vector<PredT>& preds) {
  return TemporalSCC_Tarjan<GraphT, EdgeT, PredT>(G, preds);
}