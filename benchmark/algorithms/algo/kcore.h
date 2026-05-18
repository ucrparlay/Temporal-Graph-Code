#pragma once

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "hashbag.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

// Result of computing the k-core for a *fixed* k (vs. full peeling that
// finds the largest k). `kcore_size` is the number of vertices that survive
// after repeatedly removing all vertices with degree < k.
struct KCoreFixedResult {
  uintV k;
  uintV kcore_size;
};

// Iteratively peel all vertices with degree < K from the temporal-window
// view of G. Uses the same parallel decrement / filter loop as TemporalKCore
// so it's directly comparable for timing — just parameterized by a single k.
template <class GraphT, class EdgeT, class PredT>
KCoreFixedResult TemporalKCoreFixed(const GraphT& G,
                                    const std::vector<PredT>& preds,
                                    uintV K) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)adj[u].size(); });

  // active_set holds vertices that have not yet been peeled. We peel
  // anyone with degree < K and decrement their neighbours' degrees;
  // repeat until no more peels happen.
  VertexSet active_set = AllVertices(n);

  while (true) {
    auto to_remove = parlay::filter(active_set, [&](uintV v) {
      return degrees[v] < (int)K;
    });
    if (to_remove.empty()) break;

    G.vertex_map(to_remove, [&](uintV v) {
      degrees[v] = -1;
      return 0;
    });

    auto edge_sets = G.vertex_map(
        to_remove, [&](uintV u) -> const EdgeSet<EdgeT>& { return adj[u]; });
    auto all_edges = parlay::flatten(edge_sets);

    G.edge_map(all_edges, [&](const EdgeT& e) {
      if (degrees[e.v] >= 0) {
        __sync_fetch_and_add(&degrees[e.v], -1);
      }
      return 0;
    });

    active_set = parlay::filter(active_set, [&](uintV v) {
      return degrees[v] >= 0;
    });
  }

  return {K, (uintV)active_set.size()};
}

// Static-graph variant of TemporalKCoreFixed: same iterative peel loop on a
// pre-extracted CSR. Useful for apples-to-apples comparison vs. the temporal
// path (the temporal version pays for predicate filtering each iteration).
inline KCoreFixedResult StaticKCoreFixed(const StaticGraph& SG, uintV K) {
  uintV n = SG.num_vertices();
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)SG.degree((uintV)u); });
  VertexSet active_set = AllVertices(n);

  while (true) {
    auto to_remove = parlay::filter(active_set, [&](uintV v) {
      return degrees[v] < (int)K;
    });
    if (to_remove.empty()) break;

    parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
      degrees[to_remove[i]] = -1;
    });

    parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
      uintV u = to_remove[i];
      size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);
      for (size_t j = 0; j < deg; j++) {
        if (degrees[nbrs[j]] >= 0) {
          __sync_fetch_and_add(&degrees[nbrs[j]], -1);
        }
      }
    });

    active_set = parlay::filter(active_set, [&](uintV v) {
      return degrees[v] >= 0;
    });
  }

  return {K, (uintV)active_set.size()};
}

template <class GraphT, class EdgeT, class PredT>
KCoreResult TemporalKCore(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)adj[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  VertexSet active_set = AllVertices(n);

  uintV largest_core = 0;

  while (!active_set.empty()) {
    int min_deg = parlay::reduce(
        parlay::map(active_set, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<int>());
    uintV k = (uintV)min_deg + 1;

    while (true) {
      auto to_remove = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      G.vertex_map(to_remove, [&](uintV v) {
        core_numbers[v] = k - 1;
        degrees[v] = -1;
        return 0;
      });

      auto edge_sets = G.vertex_map(to_remove, [&](uintV u) -> const EdgeSet<EdgeT>& {
        return adj[u];
      });
      auto all_edges = parlay::flatten(edge_sets);

      G.edge_map(all_edges, [&](const EdgeT& e) {
        if (degrees[e.v] >= 0) {
          __sync_fetch_and_add(&degrees[e.v], -1);
        }
        return 0;
      });

      active_set = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] >= 0;
      });
    }

    largest_core = k - 1;
  }

  return {std::move(core_numbers), largest_core};
}

KCoreResult StaticKCore(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)SG.degree((uintV)u); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  VertexSet active_set = AllVertices(n);

  uintV largest_core = 0;

  while (!active_set.empty()) {
    int min_deg = parlay::reduce(
        parlay::map(active_set, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<int>());
    uintV k = (uintV)min_deg + 1;

    while (true) {
      auto to_remove = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] < (int)k;
      });

      if (to_remove.empty()) break;

      parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
        uintV v = to_remove[i];
        core_numbers[v] = k - 1;
        degrees[v] = -1;
      });

      // Decrement neighbors' degrees
      parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
        uintV u = to_remove[i];
        size_t deg = SG.degree(u);
        const uintV* nbrs = SG.neighbors(u);
        for (size_t j = 0; j < deg; j++) {
          if (degrees[nbrs[j]] >= 0) {
            __sync_fetch_and_add(&degrees[nbrs[j]], -1);
          }
        }
      });

      active_set = parlay::filter(active_set, [&](uintV v) {
        return degrees[v] >= 0;
      });
    }

    largest_core = k - 1;
  }

  return {std::move(core_numbers), largest_core};
}


// Atomically decrements *a if *a > bound. Returns {old_value, succeeded}.
static inline std::pair<uintV, bool> fetch_and_add_bounded(uintV* a, uintV bound) {
  uintV oldV;
  do {
    oldV = *a;
    if (oldV <= bound) return {oldV, false};
  } while (!atomic_compare_and_swap(a, oldV, oldV - 1));
  return {oldV, true};
}

KCoreResult StaticKCoreHB(const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  constexpr uintV NUM_BUCKETS = 16;

  auto degrees = parlay::tabulate<uintV>(
      n, [&](size_t u) { return (uintV)SG.degree(u); });
  auto core_numbers = parlay::sequence<uintV>(n, 0);
  auto frontier = parlay::sequence<uintV>::uninitialized(n);

  // Active set: vertices not yet peeled. Replaces the O(n) full scan per k
  // batch — and lets us jump k straight to the current min active degree
  // when nothing in [k, k+NUM_BUCKETS) is left to peel.
  parlay::sequence<uintV> active =
      parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  uintV max_core = 0;

  auto buckets = parlay::tabulate<hashbag<uintV>>(
      NUM_BUCKETS, [&](size_t) { return hashbag<uintV>(n); });

  uintV k = 0;
  while (!active.empty()) {
    uintV min_deg = parlay::reduce(
        parlay::map(active, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<uintV>());
    if (min_deg >= k + NUM_BUCKETS) {
      k = (min_deg / NUM_BUCKETS) * NUM_BUCKETS;
    }

    parlay::parallel_for(0, active.size(), [&](size_t idx) {
      uintV v = active[idx];
      uintV d = degrees[v];
      if (d >= k && d < k + NUM_BUCKETS) {
        buckets[d - k].insert(v);
      }
    });

    for (uintV i = 0; i < NUM_BUCKETS; i++) {
      size_t size = buckets[i].pack_into(make_slice(frontier));
      while (size) {
        parlay::parallel_for(0, size, [&](size_t j) {
          uintV u = frontier[j];
          if (degrees[u] != k + i) return;  // stale entry — skip
          write_max(&max_core, k + i);
          core_numbers[u] = k + i;
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          for (size_t es = 0; es < deg; es++) {
            uintV v = nbrs[es];
            auto [old_deg, succeeded] = fetch_and_add_bounded(&degrees[v], k + i);
            if (succeeded) {
              uintV new_deg = old_deg - 1;
              if (new_deg >= k && new_deg < k + NUM_BUCKETS) {
                buckets[new_deg - k].insert(v);
              }
            }
          }
        });
        size = buckets[i].pack_into(make_slice(frontier));
      }
    }

    // Anyone still active must have degree >= k+NUM_BUCKETS; everything in
    // [k, k+NUM_BUCKETS) was peeled this batch (degree got pinned by
    // fetch_and_add_bounded).
    uintV cutoff = k + NUM_BUCKETS;
    active = parlay::filter(active, [&](uintV v) { return degrees[v] >= cutoff; });
    k = cutoff;
  }

  return {std::move(core_numbers), max_core};
}


template <class GraphT, class EdgeT, class PredT>
KCoreResult TemporalKCoreHB(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  // Precompute filtered adjacency (same as original temporal kcore)
  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<uintV>(
      n, [&](size_t u) { return (uintV)adj[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  auto frontier = parlay::sequence<uintV>::uninitialized(n);

  // See StaticKCoreHB for the active-set + jump-k rationale; same idea, with
  // the precomputed temporal adjacency in `adj` instead of CSR neighbours.
  parlay::sequence<uintV> active =
      parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });

  constexpr uintV NUM_BUCKETS = 16;
  uintV max_core = 0;

  auto buckets = parlay::tabulate<hashbag<uintV>>(
      NUM_BUCKETS, [&](size_t) { return hashbag<uintV>(n); });

  uintV k = 0;
  while (!active.empty()) {
    uintV min_deg = parlay::reduce(
        parlay::map(active, [&](uintV v) { return degrees[v]; }),
        parlay::minimum<uintV>());
    if (min_deg >= k + NUM_BUCKETS) {
      k = (min_deg / NUM_BUCKETS) * NUM_BUCKETS;
    }

    parlay::parallel_for(0, active.size(), [&](size_t idx) {
      uintV v = active[idx];
      uintV d = degrees[v];
      if (d >= k && d < k + NUM_BUCKETS) {
        buckets[d - k].insert(v);
      }
    });

    for (uintV i = 0; i < NUM_BUCKETS; i++) {
      size_t size = buckets[i].pack_into(make_slice(frontier));
      while (size) {
        parlay::parallel_for(0, size, [&](size_t j) {
          uintV u = frontier[j];
          if (degrees[u] != k + i) return;  // stale entry — skip
          write_max(&max_core, k + i);
          core_numbers[u] = k + i;
          for (const auto& e : adj[u]) {
            uintV v = e.v;
            auto [old_deg, succeeded] = fetch_and_add_bounded(&degrees[v], k + i);
            if (succeeded) {
              uintV new_deg = old_deg - 1;
              if (new_deg >= k && new_deg < k + NUM_BUCKETS) {
                buckets[new_deg - k].insert(v);
              }
            }
          }
        });
        size = buckets[i].pack_into(make_slice(frontier));
      }
    }

    uintV cutoff = k + NUM_BUCKETS;
    active = parlay::filter(active, [&](uintV v) { return degrees[v] >= cutoff; });
    k = cutoff;
  }

  return {std::move(core_numbers), max_core};
}
