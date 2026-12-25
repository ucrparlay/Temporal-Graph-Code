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

namespace afforest {

constexpr int NEIGHBOR_ROUNDS = 2;

inline uintV find_compress(uintV v, parlay::sequence<uintV>& comp) {
  while (comp[v] != comp[comp[v]]) {
    comp[v] = comp[comp[v]];
    v = comp[v];
  }
  return comp[v];
}


inline void link(uintV u, uintV v, parlay::sequence<uintV>& comp) {
  uintV p1 = comp[u];
  uintV p2 = comp[v];
  while (p1 != p2) {
    uintV high = p1 > p2 ? p1 : p2;
    uintV low = (p1 == high) ? p2 : p1;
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

inline void compress_all(parlay::sequence<uintV>& comp, uintV n) {
  parlay::parallel_for(0, n, [&](size_t i) {
    uintV v = (uintV)i;
    while (comp[v] != comp[comp[v]]) comp[v] = comp[comp[v]];
  });
}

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

} 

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

          return cur == prevIDs[d];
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


inline CCResult StaticCC_Afforest(const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (n == 0) return {{}, 0, 0, 0};

  auto comp = parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  for (int r = 0; r < afforest::NEIGHBOR_ROUNDS; ++r) {
    parlay::parallel_for(0, n, [&](size_t i) {
      uintV u = (uintV)i;
      if ((size_t)r < SG.degree(u)) {
        afforest::link(u, SG.neighbors(u)[r], comp);
      }
    });
    afforest::compress_all(comp, n);
  }

  uintV c = afforest::sample_frequent(comp, n);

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

  return {std::move(comp), num_components, largest,
          afforest::NEIGHBOR_ROUNDS + 1};
}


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


inline CCResult StaticCC_Ligra(
    const StaticGraph& SG,
    size_t threshold_graph_edges = 0) {

    const uintV n = SG.num_vertices();

    if (n == 0) {
        return {{}, 0, 0, 0};
    }

    constexpr uintV INVALID =
        std::numeric_limits<uintV>::max();

    constexpr size_t kEdgeGrain = 1000;

    if (threshold_graph_edges == 0) {
        threshold_graph_edges = SG.edges.size();
    }

    const size_t sparsity_threshold =
        (threshold_graph_edges > 20)
            ? threshold_graph_edges / 20
            : 1;


    auto comp = parlay::tabulate<uintV>(
        static_cast<size_t>(n),
        [](size_t i) {
            return static_cast<uintV>(i);
        });

    auto prev_comp =
        parlay::sequence<uintV>(
            static_cast<size_t>(n));

    auto initial_dense =
        parlay::sequence<uint8_t>(
            static_cast<size_t>(n),
            uint8_t{1});

    TemporalVertexSubset frontier =
        TemporalVertexSubset::FromDense(
            n,
            std::move(initial_dense));


    auto update_atomic =
        [&](uintV s, uintV d) -> bool {

        const uintV origID =
            __atomic_load_n(
                &comp[d],
                __ATOMIC_RELAXED);

        uintV cur = origID;

        while (true) {
            const uintV srcID =
                __atomic_load_n(
                    &comp[s],
                    __ATOMIC_RELAXED);

            if (srcID >= cur) {
                return false;
            }

            if (__atomic_compare_exchange_n(
                    &comp[d],
                    &cur,
                    srcID,
                    false,
                    __ATOMIC_RELAXED,
                    __ATOMIC_RELAXED)) {

                return cur == prev_comp[d];
            }
        }
    };
    size_t rounds = 0;

    while (!frontier.isEmpty()) {
        ++rounds;

        frontier.toSparse();

        const size_t m =
            frontier.numNonzeros();

        parlay::parallel_for(
            0,
            m,
            [&](size_t i) {
                const uintV u = frontier.vtx(i);

                prev_comp[u] =
                    __atomic_load_n(
                        &comp[u],
                        __ATOMIC_RELAXED);
            });

  
        auto degrees =
            parlay::sequence<size_t>(m);

        parlay::parallel_for(
            0,
            m,
            [&](size_t i) {
                const uintV u = frontier.vtx(i);

                degrees[i] =
                    static_cast<size_t>(
                        SG.degree(u));
            });

        const size_t out_degrees =
            parlay::reduce(degrees);

        const bool is_dense =
            (sparsity_threshold < m + out_degrees);

        if (is_dense) {

            frontier.toDense();

            auto next =
                parlay::sequence<uint8_t>(
                    static_cast<size_t>(n),
                    uint8_t{0});

            parlay::parallel_for(
                0,
                static_cast<size_t>(n),
                [&](size_t ii) {

                    const uintV u =
                        static_cast<uintV>(ii);

                    if (!frontier.isIn(u)) {
                        return;
                    }

                    const size_t degree =
                        SG.degree(u);

                    if (degree == 0) {
                        return;
                    }

                    const uintV* nbrs =
                        SG.neighbors(u);

                    auto process_edge =
                        [&](size_t j) {

                        const uintV v = nbrs[j];

                        if (update_atomic(u, v)) {
                            __atomic_store_n(
                                &next[v],
                                uint8_t{1},
                                __ATOMIC_RELAXED);
                        }
                    };

                    parlay::parallel_for(
                        0, degree, process_edge, kEdgeGrain);
                });

            frontier =
                TemporalVertexSubset::FromDense(
                    n,
                    std::move(next));

        } else {


            // Prefix sum of frontier degrees.
            auto scan_result =
                parlay::scan(degrees);

            auto offsets =
                std::move(scan_result.first);

            const size_t out_edge_count =
                scan_result.second;

            auto out_edges =
                parlay::sequence<uintV>::uninitialized(
                    out_edge_count);

            parlay::parallel_for(
                0,
                m,
                [&](size_t i) {

                    const uintV u =
                        frontier.vtx(i);

                    const size_t offset =
                        offsets[i];

                    const size_t degree =
                        degrees[i];

                    if (degree == 0) {
                        return;
                    }

                    const uintV* nbrs =
                        SG.neighbors(u);

                    auto process_edge =
                        [&](size_t j) {

                        const uintV v = nbrs[j];

                        uintV result = INVALID;

                        if (update_atomic(u, v)) {
                            result = v;
                        }

                        // One output slot per CSR edge.
                        out_edges[offset + j] =
                            result;
                    };

                    parlay::parallel_for(
                        0, degree, process_edge, kEdgeGrain);
                });

            // Keep successful updates.
            auto next_sparse =
                parlay::filter(
                    out_edges,
                    [&](uintV v) {
                        return v != INVALID;
                    });

            frontier =
                TemporalVertexSubset(
                    n,
                    std::move(next_sparse));
        }
    }

    // Statistics computed separately by benchmark.
    return {
        std::move(comp),
        0,
        0,
        static_cast<int>(rounds)
    };
}

inline CCResult StaticCC_Ligra_Kernel(
    const StaticGraph& SG,
    size_t threshold_graph_edges = 0) {

    return StaticCC_Ligra(
        SG,
        threshold_graph_edges);
}


inline CCResult StaticCC(const StaticGraph& SG) {
    auto result = StaticCC_Ligra_Kernel(SG);
    FillCCStats(result);
    return result;
}
