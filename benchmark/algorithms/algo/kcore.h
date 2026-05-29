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
//
// Simple-graph k-core: per-vertex neighbour lists are deduplicated so each
// (u,v) pair contributes 1 to the degree even when the temporal window
// contains multiple edges between u and v at different timestamps. Without
// the dedup, the multigraph degrees inflate cores arbitrarily (especially
// on social/transaction graphs with repeated interactions).
template <class GraphT, class EdgeT, class PredT>
KCoreFixedResult TemporalKCoreFixed(const GraphT& G,
                                    const std::vector<PredT>& preds,
                                    uintV K) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    auto edges = G.get_edges((uintV)u, preds);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(edges.size());
    for (const auto& e : edges) nbrs.push_back(e.v);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)neighbors[u].size(); });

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

    auto nbr_sets = G.vertex_map(
        to_remove, [&](uintV u) -> const parlay::sequence<uintV>& { return neighbors[u]; });
    auto all_nbrs = parlay::flatten(nbr_sets);

    parlay::parallel_for(0, all_nbrs.size(), [&](size_t i) {
      uintV v = all_nbrs[i];
      if (degrees[v] >= 0) {
        __sync_fetch_and_add(&degrees[v], -1);
      }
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
//
// Same simple-graph dedup as the temporal version: even if the underlying
// CSR carries multi-edges (ExtractStaticGraph does not deduplicate them),
// each (u,v) pair contributes 1 to degree here.
inline KCoreFixedResult StaticKCoreFixed(const StaticGraph& SG, uintV K) {
  uintV n = SG.num_vertices();

  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    size_t deg = SG.degree((uintV)u);
    const uintV* raw = SG.neighbors((uintV)u);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(deg);
    for (size_t j = 0; j < deg; ++j) nbrs.push_back(raw[j]);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)neighbors[u].size(); });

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
      const auto& nbrs = neighbors[u];
      for (uintV v : nbrs) {
        if (degrees[v] >= 0) {
          __sync_fetch_and_add(&degrees[v], -1);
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

  // Simple-graph k-core: dedup multi-edges per vertex (see TemporalKCoreFixed
  // for the rationale).
  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    auto edges = G.get_edges((uintV)u, preds);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(edges.size());
    for (const auto& e : edges) nbrs.push_back(e.v);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)neighbors[u].size(); });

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

      auto nbr_sets = G.vertex_map(to_remove, [&](uintV u) -> const parlay::sequence<uintV>& {
        return neighbors[u];
      });
      auto all_nbrs = parlay::flatten(nbr_sets);

      parlay::parallel_for(0, all_nbrs.size(), [&](size_t i) {
        uintV v = all_nbrs[i];
        if (degrees[v] >= 0) {
          __sync_fetch_and_add(&degrees[v], -1);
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

KCoreResult StaticKCore(const StaticGraph& SG) {
  uintV n = SG.num_vertices();

  // Simple-graph k-core: dedup multi-edges from the CSR per vertex.
  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    size_t deg = SG.degree((uintV)u);
    const uintV* raw = SG.neighbors((uintV)u);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(deg);
    for (size_t j = 0; j < deg; ++j) nbrs.push_back(raw[j]);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)neighbors[u].size(); });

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
        const auto& nbrs = neighbors[u];
        for (uintV v : nbrs) {
          if (degrees[v] >= 0) {
            __sync_fetch_and_add(&degrees[v], -1);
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

  // Simple-graph k-core: dedup CSR neighbours per vertex so each (u,v) pair
  // contributes 1 to degree.
  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    size_t deg = SG.degree((uintV)u);
    const uintV* raw = SG.neighbors((uintV)u);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(deg);
    for (size_t j = 0; j < deg; ++j) nbrs.push_back(raw[j]);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<uintV>(
      n, [&](size_t u) { return (uintV)neighbors[u].size(); });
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
          const auto& nbrs = neighbors[u];
          for (uintV v : nbrs) {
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

  // Simple-graph k-core: deduplicate per-vertex temporal neighbours so each
  // (u,v) pair contributes 1 to degree (see TemporalKCoreFixed for why).
  auto neighbors = parlay::tabulate<parlay::sequence<uintV>>(n, [&](size_t u) {
    auto edges = G.get_edges((uintV)u, preds);
    parlay::sequence<uintV> nbrs;
    nbrs.reserve(edges.size());
    for (const auto& e : edges) nbrs.push_back(e.v);
    std::sort(nbrs.begin(), nbrs.end());
    auto last = std::unique(nbrs.begin(), nbrs.end());
    nbrs.resize(last - nbrs.begin());
    return nbrs;
  });
  auto degrees = parlay::tabulate<uintV>(
      n, [&](size_t u) { return (uintV)neighbors[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  auto frontier = parlay::sequence<uintV>::uninitialized(n);

  // See StaticKCoreHB for the active-set + jump-k rationale; same idea, with
  // the precomputed temporal neighbours in `neighbors` instead of the CSR.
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
          for (uintV v : neighbors[u]) {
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
