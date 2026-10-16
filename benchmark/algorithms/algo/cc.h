#pragma once

#include <unordered_map>
#include "temporal_edge_map.h"
#include "temporal_graph.h"
#include "temporal_vertex_subset.h"
#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "hashbag.h"

struct CCResult {
  parlay::sequence<uintV> component_ids;
  size_t num_components;
  size_t largest_component;
  int iterations;
};

// ----------------------- helpers -----------------------

// Number of components + size of the largest, from a final labelling where
// vertices in the same component share a label.
inline std::pair<size_t, size_t> CountComponents(
    const parlay::sequence<uintV>& ids) {
  if (ids.empty()) return {0, 0};
  auto comp_count = parlay::histogram_by_key(
      parlay::tabulate<uintV>(ids.size(), [&](size_t i) { return ids[i]; }));
  size_t largest = 0;
  for (auto& [id, cnt] : comp_count) {
    if ((size_t)cnt > largest) largest = (size_t)cnt;
  }
  return {comp_count.size(), largest};
}

// Afforest (Sutton, Ben-Nun, Barak, IPDPS'18 / GAP-style): a lock-free
// union-find connected-components algorithm.
//   1. "Sample" link a few neighbours per vertex (NEIGHBOR_ROUNDS) -> a forest
//      that, after compression, collapses the giant component into one tree;
//   2. find the most frequent label by sampling -> the giant component `c`;
//   3. "Finalize" by linking the *remaining* neighbours of every vertex NOT in
//      `c` (every cross edge is seen from its non-`c` endpoint, so skipping
//      `c`'s adjacency is exact and avoids re-scanning the dense core).
// The graph is symmetrized (bidirectional=true) so a single neighbour list
// serves both directions. Result is the exact connected-components partition,
// identical to label propagation; only the label values differ.

namespace afforest {

constexpr int NEIGHBOR_ROUNDS = 2;

// Path-halving find of v's current root in the union-find forest `comp`.
inline uintV find_compress(uintV v, parlay::sequence<uintV>& comp) {
  while (comp[v] != comp[comp[v]]) {
    comp[v] = comp[comp[v]];
    v = comp[v];
  }
  return comp[v];
}

// Lock-free hook of the trees containing u and v (GAP's Link).
inline void link(uintV u, uintV v, parlay::sequence<uintV>& comp) {
  uintV p1 = comp[u];
  uintV p2 = comp[v];
  while (p1 != p2) {
    uintV high = p1 > p2 ? p1 : p2;
    uintV low = (p1 == high) ? p2 : p1;  // the other (no overflow)
    uintV p_high = comp[high];
    if (p_high == low) break;
    if (p_high == high &&
        atomic_compare_and_swap(&comp[high], high, low)) {
      break;
    }
    p1 = comp[comp[high]];
    p2 = comp[low];
  }
}

// Compress every vertex's pointer to its component ROOT. Must be called in a
// link-free phase (no concurrent link()). The per-vertex `while` loop iterates
// to the root (not a single halving pass): it stops only when comp[v] is a root
// (comp[v]==comp[comp[v]] holds only at a self-pointing root, since link keeps
// parent<child so the forest is acyclic). After this, distinct comp[] values
// equal the number of connected components exactly.
inline void compress_all(parlay::sequence<uintV>& comp, uintV n) {
  parlay::parallel_for(0, n, [&](size_t i) {
    uintV v = (uintV)i;
    while (comp[v] != comp[comp[v]]) comp[v] = comp[comp[v]];
  });
}

// Approximate mode of comp[] from a fixed sample (the giant component).
inline uintV sample_frequent(const parlay::sequence<uintV>& comp, uintV n) {
  constexpr int kSamples = 1024;
  std::unordered_map<uintV, int> counts;
  counts.reserve(kSamples * 2);
  for (int i = 0; i < kSamples; ++i) {
    uintV idx = (uintV)(parlay::hash64((uint64_t)i) % (uint64_t)n);
    counts[comp[idx]]++;
  }
  uintV best = comp[0];
  int best_cnt = -1;
  for (auto& [label, cnt] : counts) {
    if (cnt > best_cnt) {
      best_cnt = cnt;
      best = label;
    }
  }
  return best;
}

}  // namespace afforest

template <class GraphT, class EdgeT, class PredT>
CCResult old_TemporalCC(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    G.vertex_map(all, [&](uintV u) {
      auto edges = G.get_edges(u, preds);
      G.edge_map(edges, [&](const EdgeT& e) {
        if (write_min(&ids[e.v], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
        return 0;
      });
      return 0;
    });

    changed = any_changed.load(std::memory_order_relaxed);
    iter++;
  }

  auto [num_components, largest] = CountComponents(ids);
  return {std::move(ids), num_components, largest, iter};
}

template <class GraphT, class EdgeT, class PredT>
CCResult TemporalCC(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  VertexSet all = AllVertices(n);

  auto comp = parlay::tabulate<uintV>(n, [](size_t i) {
    return (uintV)i;
  });

  G.vertex_map(all, [&](uintV u) {
    auto edges = G.get_edges(u, preds);
    G.edge_map(edges, [&](const EdgeT& e) {
      afforest::link(u, e.v, comp);
      return 0;
    });
    return 0;
  });

  afforest::compress_all(comp, n);

  // Statistics are computed outside the timed algorithm.
  return {std::move(comp), 0, 0, 1};
}

inline void FillCCStats(CCResult& result) {
    auto [num_components, largest] =
        CountComponents(result.component_ids);

    result.num_components = num_components;
    result.largest_component = largest;
}
template <class GraphT>
CCResult TemporalCC_ligra(
    const GraphT& G,
    const std::vector<typename GraphT::Predicate>& preds) {

  using Edge = typename GraphT::Edge;

  const uintV n = G.num_vertices();

  if (n == 0) {
    return {{}, 0, 0, 0};
  }

  auto comp = parlay::tabulate<uintV>(
      static_cast<size_t>(n),
      [](size_t i) {
        return static_cast<uintV>(i);
      });

  auto prev_comp =
      parlay::sequence<uintV>(static_cast<size_t>(n));

  auto dense_frontier =
      parlay::sequence<uint8_t>(
          static_cast<size_t>(n),
          uint8_t{1});

  TemporalVertexSubset frontier =
      TemporalVertexSubset::FromDense(
          n,
          std::move(dense_frontier));
  TemporalEdgeMap<GraphT> edge_map(G);

  size_t rounds = 0;

  struct CC_F {
    uintV* IDs;
    uintV* prevIDs;

    inline bool cond(uintV /*d*/) const {
      return true;
    }

    inline bool updateAtomic(
        uintV s,
        uintV d,
        const Edge& /*e*/) const {

      uintV origID =
          __atomic_load_n(
              &IDs[d],
              __ATOMIC_RELAXED);

      uintV cur = origID;

      while (true) {

        const uintV srcID =
            __atomic_load_n(
                &IDs[s],
                __ATOMIC_RELAXED);

        if (srcID >= cur) {
          return false;
        }

        if (__atomic_compare_exchange_n(
                &IDs[d],
                &cur,
                srcID,
                false,
                __ATOMIC_RELAXED,
                __ATOMIC_RELAXED)) {

          return origID == prevIDs[d];
        }

      }
    }
  };

  while (!frontier.isEmpty()) {
    ++rounds;

    frontier.toSparse();

    const size_t frontier_size =
        frontier.numNonzeros();

    parlay::parallel_for(
        0,
        frontier_size,
        [&](size_t i) {
          const uintV u = frontier.vtx(i);
          prev_comp[u] = comp[u];
        });

    CC_F f{
        comp.data(),
        prev_comp.data()
    };

    TemporalVertexSubset output =
        edge_map.temporalEdgeMap(
            frontier,
            preds,
            f);

    frontier = std::move(output);
  }
  return {
      std::move(comp),
      0,  // computed outside timing
      0,  // computed outside timing
      static_cast<int>(rounds)
  };
}

// ----------------------- static CC: Afforest -----------------------

inline CCResult StaticCC_Afforest(const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  auto comp = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  // 1. sample rounds: link the r-th neighbour of every vertex, then compress.
  for (int r = 0; r < afforest::NEIGHBOR_ROUNDS; ++r) {
    parlay::parallel_for(0, n, [&](size_t i) {
      uintV u = (uintV)i;
      if ((size_t)r < SG.degree(u)) {
        afforest::link(u, SG.neighbors(u)[r], comp);
      }
    });
    afforest::compress_all(comp, n);
  }

  // 2. the giant component (skip its adjacency in the finalize pass). Sampled
  // right after the sample-loop's final compress_all, so comp[] is fully rooted
  // and `c` is guaranteed to be a real root (the skip test compares roots).
  uintV c = afforest::sample_frequent(comp, n);

  // 3. finalize: link the remaining neighbours of every non-giant vertex.
  parlay::parallel_for(0, n, [&](size_t i) {
    uintV u = (uintV)i;
    if (comp[u] == c) return;
    const size_t deg = SG.degree(u);
    const uintV* nb = SG.neighbors(u);
    for (size_t j = afforest::NEIGHBOR_ROUNDS; j < deg; ++j) {
      afforest::link(u, nb[j], comp);
    }
  });
  afforest::compress_all(comp, n);

  auto [num_components, largest] = CountComponents(comp);
  // Afforest is not iterative; report the number of structural passes.
  return {std::move(comp), num_components, largest,
          afforest::NEIGHBOR_ROUNDS + 1};
}

// Original min-label propagation (kept for A/B verification and as a fallback).
inline CCResult StaticCC_LabelProp(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  auto ids = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  int iter = 0;
  bool changed = true;
  while (changed) {
    changed = false;
    std::atomic<bool> any_changed{false};

    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {
      uintV u = (uintV)uu;
      size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);
      for (size_t i = 0; i < deg; i++) {
        if (write_min(&ids[nbrs[i]], ids[u])) {
          any_changed.store(true, std::memory_order_relaxed);
        }
      }
    });

    changed = any_changed.load(std::memory_order_relaxed);
    iter++;
  }

  auto [num_components, largest] = CountComponents(ids);
  return {std::move(ids), num_components, largest, iter};
}

inline CCResult StaticCC_Ligra(const StaticGraph& SG) {
  const uintV n = SG.num_vertices();

  if (n == 0) {
    return {{}, 0, 0, 0};
  }

  // A/B testing:
  // false = original implementation
  // true  = CSR high-degree parallel optimization
  constexpr bool kEnableHighDegreeParallel = true;

  // Only split very large CSR adjacency lists.
  constexpr size_t kHighDegreeThreshold = 65536;
  constexpr size_t kEdgeGrain = 4096;

  // Same label initialization.
  auto comp = parlay::tabulate<uintV>(
      n, [](size_t i) {
        return static_cast<uintV>(i);
      });

  // Same initial frontier.
  auto frontier = parlay::tabulate<uintV>(
      n, [](size_t i) {
        return static_cast<uintV>(i);
      });

  // Keep the original hashbag implementation.
  hashbag<uintV> next_bag(
      std::max<size_t>(static_cast<size_t>(n), 1));

  auto packed_frontier =
      parlay::sequence<uintV>::uninitialized(n);

  auto marked =
      std::make_unique<std::atomic<uint8_t>[]>(n);

  parlay::parallel_for(0, n, [&](size_t i) {
    marked[i].store(0, std::memory_order_relaxed);
  });

  int iterations = 0;

  while (!frontier.empty()) {
    ++iterations;

    next_bag.clear();

    // Same frontier mark reset.
    parlay::parallel_for(
        0, frontier.size(),
        [&](size_t i) {
          marked[frontier[i]].store(
              0, std::memory_order_relaxed);
        });

    // Sparse push, preserving the original
    // asynchronous atomic-min semantics.
    parlay::parallel_for(
        0, frontier.size(),
        [&](size_t i) {
          const uintV u = frontier[i];

          const uintV src_label =
              __atomic_load_n(
                  &comp[u], __ATOMIC_RELAXED);

          const size_t degree = SG.degree(u);
          if (degree == 0) return;

          const uintV* nbrs = SG.neighbors(u);

          // The original per-edge update logic.
          auto process_edge = [&](size_t j) {
            const uintV v = nbrs[j];

            uintV old_label =
                __atomic_load_n(
                    &comp[v], __ATOMIC_RELAXED);

            while (src_label < old_label) {
              if (__atomic_compare_exchange_n(
                      &comp[v],
                      &old_label,
                      src_label,
                      false,
                      __ATOMIC_RELAXED,
                      __ATOMIC_RELAXED)) {

                if (marked[v].exchange(
                        1,
                        std::memory_order_relaxed) == 0) {
                  next_bag.insert(v);
                }

                break;
              }
            }
          };

          // CSR-specific optimization:
          //
          // Normal degree:
          //   Sequential scan of contiguous neighbors.
          //
          // Extremely high degree:
          //   Split the same contiguous neighbor array
          //   into parallel chunks.
          //
          // Frontier and update semantics are unchanged.
          if constexpr (kEnableHighDegreeParallel) {
            if (degree >= kHighDegreeThreshold) {
              parlay::parallel_for(
                  0,
                  degree,
                  process_edge,
                  kEdgeGrain);
            } else {
              for (size_t j = 0; j < degree; ++j) {
                process_edge(j);
              }
            }
          } else {
            for (size_t j = 0; j < degree; ++j) {
              process_edge(j);
            }
          }
        });

    // Same next-frontier generation.
    const size_t next_size =
        next_bag.pack_into(
            parlay::make_slice(packed_frontier));

    frontier = parlay::tabulate<uintV>(
        next_size,
        [&](size_t i) {
          return packed_frontier[i];
        });
  }

  return {
      std::move(comp),
      0,
      0,
      iterations
  };
}

inline CCResult StaticCC_Ligra_Kernel(const StaticGraph& SG) {
    return StaticCC_Ligra(SG);
}

// Full interface: kernel + component statistics.
inline CCResult StaticCC(const StaticGraph& SG) {
    auto result = StaticCC_Ligra_Kernel(SG);
    FillCCStats(result);
    return result;
}
