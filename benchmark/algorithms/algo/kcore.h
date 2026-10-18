#pragma once

#include <chrono>
#include <iostream>
#include <atomic>
#include <new>

#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "hashbag.h"
#include "sampler.h"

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

// --------- Fixed-k peeling with hub-degree sampling (kcore_k fast path) ----
//
// Methodology adapted from the bucketed sampling k-core decomposition: with a
// single fixed K the bucket hierarchy collapses to one frontier, and three
// ideas survive:
//   1. bounded atomic decrement — remaining degrees are pinned at K-1, and
//      the unique thread that performs the K -> K-1 transition owns the
//      enqueue, so a vertex enters the frontier exactly once;
//   2. thread-local chaining queues — a peel that drops a neighbour below K
//      continues inside the same task, shortening synchronous rounds;
//   3. hub sampling — for a vertex whose slack (deg - K) is large, removals
//      are not tracked with per-edge atomics. Each removed neighbour "hits"
//      the hub's sampler with probability p; after H hits an exact recount
//      runs between rounds. Because K is fixed, p is calibrated once per
//      arming against the hub's current slack: p = H / (kBeta * slack), so
//      the recount triggers (w.h.p.) when about kBeta of the slack has been
//      consumed — long before the hub could actually fall below K.
//
// Sampling never changes the answer: when the frontier drains, every vertex
// still in sample mode is recounted exactly once (verification sweep) and
// demoted to exact counting; any vertex found below K re-opens the frontier.
// The result is therefore always identical to the plain implementation —
// hashing only affects the schedule, not the output.
namespace kcore_fixed_sampled {

constexpr double kBeta = 0.5;       // recount after ~kBeta * slack removals
constexpr size_t kLocalQueueSize = 128;
constexpr size_t kSeqBlock = 1024;  // below this degree, scan sequentially

// min_slack: a vertex is armed for sampling iff deg - K >= min_slack
// (--kcore_k_sample_slack; mirrors the sample_threshold degree gate of the
// original sampled decomposition).
inline KCoreFixedResult PeelFixed(
    const parlay::sequence<parlay::sequence<uintV>>& neighbors, uintV K,
    uintV min_slack) {
  const size_t n = neighbors.size();
  if (n == 0) return {K, 0};

  // Exact remaining degree; authoritative only while !sample_mode[v].
  auto deg = parlay::tabulate<uintV>(
      n, [&](size_t v) { return (uintV)neighbors[v].size(); });
  parlay::sequence<uint8_t> peeled(n, (uint8_t)0);

  const uint32_t H = 64 * (uint32_t)parlay::log2_up(n + 1);
  parlay::sequence<bool> sample_mode(n, false);
  parlay::sequence<Sampler> samplers;
  // No-wrap hub test: deg >= K and slack >= min_slack (adding to K could
  // overflow for absurd K values).
  auto is_hub = [&](uintV d) { return d >= K && d - K >= min_slack; };
  size_t num_hubs = parlay::count_if(parlay::iota<uintV>((uintV)n),
                                     [&](uintV v) { return is_hub(deg[v]); });
  auto arm = [&](uintV v, uintV d) {
    double rate = std::min(1.0, (double)H / (kBeta * (double)(d - K)));
    // placement-new: the sequence's storage is uninitialized, so start the
    // Sampler's lifetime properly instead of calling reset() on raw bytes.
    new (&samplers[v]) Sampler((size_t)H, rate);
    sample_mode[v] = true;
  };
  if (num_hubs > 0) {
    samplers = parlay::sequence<Sampler>::uninitialized(n);
    parlay::parallel_for(0, n, [&](size_t v) {
      if (is_hub(deg[v])) arm((uintV)v, deg[v]);
    });
  }
  bool sampling_on = num_hubs > 0;

  hashbag<uintV> next_bag(n);
  hashbag<uintV> counting_bag(n);
  auto frontier = parlay::sequence<uintV>::uninitialized(n);
  std::atomic<bool> any_callback{false};

  // Propagate the removal of u to a (not yet peeled) neighbour v.
  auto on_neighbor = [&](uintV u, uintV v, uintV* lq, size_t* rear) {
    if (peeled[v]) return;
    if (sampling_on && sample_mode[v]) {
      bool callback = false;
      samplers[v].sample(parlay::hash32((uint32_t)(u * n + v)), callback);
      if (callback) {
        counting_bag.insert(v);
        any_callback.store(true, std::memory_order_relaxed);
      }
    } else {
      auto [old_deg, ok] = fetch_and_add_bounded(&deg[v], K - 1);
      if (ok && old_deg == K) {
        if (lq != nullptr && *rear < kLocalQueueSize) {
          lq[(*rear)++] = v;
        } else {
          next_bag.insert(v);
        }
      }
    }
  };

  auto process_peeled = [&](uintV u, uintV* lq, size_t* rear) {
    const auto& nb = neighbors[u];
    if (nb.size() < kSeqBlock) {
      for (uintV v : nb) on_neighbor(u, v, lq, rear);
    } else {
      parlay::parallel_for(0, nb.size(), [&](size_t j) {
        on_neighbor(u, nb[j], nullptr, nullptr);
      });
    }
  };

  auto exact_count = [&](uintV v) -> uintV {
    return (uintV)parlay::count_if(neighbors[v],
                                   [&](uintV w) { return !peeled[w]; });
  };

  // Initial frontier: everything already below K. (Armed hubs always have
  // deg >= K + kMinSlack, so they can never be here.)
  size_t cur;
  {
    auto init = parlay::filter(parlay::iota<uintV>((uintV)n),
                               [&](uintV v) { return deg[v] < K; });
    cur = init.size();
    parlay::parallel_for(0, cur, [&](size_t i) { frontier[i] = init[i]; });
  }

  while (true) {
    if (cur == 0) {
      if (!sampling_on) break;
      // Verification sweep: recount every vertex still in sample mode and
      // demote it to exact counting; below-K stragglers re-open the frontier.
      auto pending =
          parlay::filter(parlay::iota<uintV>((uintV)n), [&](uintV v) {
            return !peeled[v] && sample_mode[v];
          });
      sampling_on = false;
      parlay::parallel_for(0, pending.size(), [&](size_t i) {
        uintV v = pending[i];
        uintV d = exact_count(v);
        deg[v] = d;
        sample_mode[v] = false;
        if (d < K) next_bag.insert(v);
      });
      cur = next_bag.pack_into(parlay::make_slice(frontier));
      if (cur == 0) break;
    }

    any_callback.store(false, std::memory_order_relaxed);
    parlay::parallel_for(
        0, cur,
        [&](size_t i) {
          uintV lq[kLocalQueueSize];
          size_t front = 0, rear = 0;
          lq[rear++] = frontier[i];
          while (front < rear) {
            uintV u = lq[front++];
            // CAS makes processing idempotent even if a vertex were ever
            // enqueued twice.
            if (!atomic_compare_and_swap(&peeled[u], (uint8_t)0, (uint8_t)1))
              continue;
            process_peeled(u, lq, &rear);
          }
        },
        1);

    // Between rounds peeled[] is stable: serve the exact-recount requests
    // raised by sampler callbacks.
    if (any_callback.load(std::memory_order_relaxed)) {
      auto requests = counting_bag.pack();
      parlay::parallel_for(0, requests.size(), [&](size_t i) {
        uintV v = requests[i];
        if (peeled[v]) return;
        uintV d = exact_count(v);
        if (d < K) {
          sample_mode[v] = false;
          deg[v] = d;
          next_bag.insert(v);
        } else if (d - K >= min_slack) {
          arm(v, d);  // still plenty of slack: keep sampling, recalibrated
        } else {
          sample_mode[v] = false;  // close to K now: exact atomics from here
          deg[v] = d;
        }
      });
    }
    cur = next_bag.pack_into(parlay::make_slice(frontier));
  }

  uintV survivors = (uintV)parlay::count_if(
      parlay::iota<uintV>((uintV)n), [&](uintV v) { return !peeled[v]; });
  return {K, survivors};
}

// Plain filter-loop peel on prebuilt neighbour lists — semantics identical to
// StaticKCoreFixed/TemporalKCoreFixed. Used as the fallback when no vertex is
// worth sampling.
inline KCoreFixedResult PeelFixedSimple(
    const parlay::sequence<parlay::sequence<uintV>>& neighbors, uintV K) {
  uintV n = (uintV)neighbors.size();
  auto degrees = parlay::tabulate<int>(
      n, [&](size_t u) { return (int)neighbors[u].size(); });
  VertexSet active_set = AllVertices(n);
  while (true) {
    auto to_remove = parlay::filter(
        active_set, [&](uintV v) { return degrees[v] < (int)K; });
    if (to_remove.empty()) break;
    parlay::parallel_for(0, to_remove.size(),
                         [&](size_t i) { degrees[to_remove[i]] = -1; });
    parlay::parallel_for(0, to_remove.size(), [&](size_t i) {
      uintV u = to_remove[i];
      for (uintV v : neighbors[u]) {
        if (degrees[v] >= 0) {
          __sync_fetch_and_add(&degrees[v], -1);
        }
      }
    });
    active_set = parlay::filter(active_set,
                                [&](uintV v) { return degrees[v] >= 0; });
  }
  return {K, (uintV)active_set.size()};
}

enum class KCoreKImpl { kAuto, kSampled, kSimple };

// Data-driven switch (mirrors contains_sampling_nodes in the original sampled
// decomposition): engage the sampling engine only if some vertex has at least
// min_slack degree above K — otherwise the plain filter loop is cheaper (the
// frontier/hashbag machinery costs more than it saves when there is no hub
// contention to avoid).
inline KCoreFixedResult PeelFixedDispatch(
    const parlay::sequence<parlay::sequence<uintV>>& neighbors, uintV K,
    KCoreKImpl impl, uintV min_slack) {
  if (impl == KCoreKImpl::kAuto) {
    bool has_hub =
        parlay::count_if(parlay::iota<uintV>((uintV)neighbors.size()),
                         [&](uintV v) {
                           uintV d = (uintV)neighbors[v].size();
                           return d >= K && d - K >= min_slack;
                         }) > 0;
    impl = has_hub ? KCoreKImpl::kSampled : KCoreKImpl::kSimple;
  }
  return impl == KCoreKImpl::kSampled ? PeelFixed(neighbors, K, min_slack)
                                      : PeelFixedSimple(neighbors, K);
}

}  // namespace kcore_fixed_sampled

// Wrappers matching the *KCoreFixed interfaces: same neighbour construction
// (window filter + simple-graph dedup), then impl selection (auto = sample
// only when a high-degree vertex exists). Results are identical to
// TemporalKCoreFixed/StaticKCoreFixed for every impl choice.
// Temporal: supports both timestamp and interval graphs.
namespace kcore_compact_detail {

using ProfileClock = std::chrono::steady_clock;

inline double ElapsedMs(
    ProfileClock::time_point a,
    ProfileClock::time_point b) {
  return std::chrono::duration<double, std::milli>(
      b - a).count();
}

// Compact candidates and build an old-ID -> new-ID mapping.
//
// new_to_old[i] = original vertex ID
// old_to_new[u] = compact vertex ID, or INVALID if excluded.
struct CandidateMap {
  parlay::sequence<uintV> new_to_old;
  parlay::sequence<uintV> old_to_new;
};

inline CandidateMap BuildCandidateMap(
    const parlay::sequence<uint8_t>& candidate) {

  const size_t n = candidate.size();
  const uintV INVALID = std::numeric_limits<uintV>::max();

  CandidateMap mapping;

  mapping.new_to_old = parlay::filter(
      parlay::iota<uintV>(static_cast<uintV>(n)),
      [&](uintV u) {
        return candidate[u] != 0;
      });

  mapping.old_to_new = parlay::sequence<uintV>(n, INVALID);

  parlay::parallel_for(
      0, mapping.new_to_old.size(),
      [&](size_t i) {
        uintV old_id = mapping.new_to_old[i];
        mapping.old_to_new[old_id] = static_cast<uintV>(i);
      });

  return mapping;
}

inline void PrintProfile(
    const char* type,
    uintV K,
    bool use_filter,
    size_t num_candidates,
    ProfileClock::time_point t0,
    ProfileClock::time_point t1,
    ProfileClock::time_point t2,
    ProfileClock::time_point t3,
    ProfileClock::time_point t4,
    const KCoreFixedResult& result) {

  std::cerr
      << "[kcore_profile]"
      << " type=" << type
      << " k=" << K
      << " filter=" << (use_filter ? 1 : 0)
      << " candidates=" << num_candidates
      << " filter_ms=" << ElapsedMs(t0, t1)
      << " build_ms=" << ElapsedMs(t1, t2)
      << " peel_ms=" << ElapsedMs(t2, t3)
      << " cleanup_ms=" << ElapsedMs(t3, t4)
      << " total_ms=" << ElapsedMs(t0, t4)
      << " kcore_size=" << result.kcore_size
      << '\n';
}

}  // namespace kcore_compact_detail


// ============================================================
// Temporal: timestamp and interval graphs
// ============================================================

template <class GraphT, class EdgeT, class PredT>
KCoreFixedResult TemporalKCoreFixedSelect(
    const GraphT& G,
    const std::vector<PredT>& preds,
    uintV K,
    kcore_fixed_sampled::KCoreKImpl impl,
    uintV min_slack) {

  using namespace kcore_compact_detail;

  const uintV n = G.num_vertices();
  const bool use_filter = (K > 8);

  const auto t0 = ProfileClock::now();

  KCoreFixedResult result{K, 0};
  ProfileClock::time_point t1, t2, t3;

  size_t num_candidates = n;

  {
    if (!use_filter) {

      // Original path for K <= 8.
      t1 = ProfileClock::now();

      auto neighbors =
          parlay::tabulate<parlay::sequence<uintV>>(
              n, [&](size_t uu) {
                uintV u = static_cast<uintV>(uu);
                parlay::sequence<uintV> nbrs;

                G.for_each_edge(u, preds, [&](const auto& e) {
                  nbrs.push_back(e.v);
                });

                std::sort(nbrs.begin(), nbrs.end());
                auto last = std::unique(nbrs.begin(), nbrs.end());
                nbrs.resize(last - nbrs.begin());

                return nbrs;
              });

      t2 = ProfileClock::now();

      result = kcore_fixed_sampled::PeelFixedDispatch(
          neighbors, K, impl, min_slack);

      t3 = ProfileClock::now();

    } else {

      // Step 1: Raw-degree filtering.
      auto candidate = parlay::tabulate<uint8_t>(
          n, [&](size_t uu) {
            uintV u = static_cast<uintV>(uu);

            return static_cast<uint8_t>(
                G.num_neighbors(u, preds) >= K);
          });

      // Step 2: Compact candidate IDs.
      auto mapping = BuildCandidateMap(candidate);

      num_candidates = mapping.new_to_old.size();

      t1 = ProfileClock::now();

      // Exact early termination:
      // a nonempty K-core needs at least K+1 vertices.
      if (num_candidates > static_cast<size_t>(K)) {

        // Step 3: Build only candidate-induced adjacency.
        auto neighbors =
            parlay::tabulate<parlay::sequence<uintV>>(
                num_candidates, [&](size_t ii) {

                  const uintV old_u = mapping.new_to_old[ii];

                  parlay::sequence<uintV> nbrs;

                  G.for_each_edge(
                      old_u, preds, [&](const auto& e) {

                        const uintV new_v =
                            mapping.old_to_new[e.v];

                        if (new_v !=
                            std::numeric_limits<uintV>::max()) {
                          nbrs.push_back(new_v);
                        }
                      });

                  std::sort(nbrs.begin(), nbrs.end());
                  auto last =
                      std::unique(nbrs.begin(), nbrs.end());
                  nbrs.resize(last - nbrs.begin());

                  return nbrs;
                });

        t2 = ProfileClock::now();

        // Peeling operates on compact IDs.
        result = kcore_fixed_sampled::PeelFixedDispatch(
            neighbors, K, impl, min_slack);

        t3 = ProfileClock::now();

      } else {
        // No K-core can exist.
        t2 = t1;
        t3 = t2;
      }
    }

  }  // Free adjacency and candidate mapping.

  const auto t4 = ProfileClock::now();

  PrintProfile(
      "temporal", K, use_filter, num_candidates,
      t0, t1, t2, t3, t4, result);

  return result;
}


// ============================================================
// Static: extracted StaticGraph
// ============================================================

inline KCoreFixedResult StaticKCoreFixedSelect(
    const StaticGraph& SG,
    uintV K,
    kcore_fixed_sampled::KCoreKImpl impl,
    uintV min_slack) {

  using namespace kcore_compact_detail;

  const uintV n = SG.num_vertices();
  const bool use_filter = (K > 8);

  const auto t0 = ProfileClock::now();

  KCoreFixedResult result{K, 0};
  ProfileClock::time_point t1, t2, t3;

  size_t num_candidates = n;

  {
    if (!use_filter) {

      // Original path
      t1 = ProfileClock::now();

      auto neighbors =
          parlay::tabulate<parlay::sequence<uintV>>(
              n, [&](size_t uu) {
                uintV u = static_cast<uintV>(uu);
                parlay::sequence<uintV> nbrs;

                const size_t d = SG.degree(u);
                const uintV* raw = SG.neighbors(u);

                nbrs.reserve(d);

                for (size_t j = 0; j < d; ++j) {
                  nbrs.push_back(raw[j]);
                }

                std::sort(nbrs.begin(), nbrs.end());
                auto last = std::unique(nbrs.begin(), nbrs.end());
                nbrs.resize(last - nbrs.begin());

                return nbrs;
              });

      t2 = ProfileClock::now();

      result = kcore_fixed_sampled::PeelFixedDispatch(
          neighbors, K, impl, min_slack);

      t3 = ProfileClock::now();

    } else {

      // Step 1: Raw-degree filtering.
      auto candidate = parlay::tabulate<uint8_t>(
          n, [&](size_t uu) {
            uintV u = static_cast<uintV>(uu);

            return static_cast<uint8_t>(
                SG.degree(u) >= K);
          });

      // Step 2: Compact candidates.
      auto mapping = BuildCandidateMap(candidate);

      num_candidates = mapping.new_to_old.size();

      t1 = ProfileClock::now();

      if (num_candidates > static_cast<size_t>(K)) {

        auto neighbors =
            parlay::tabulate<parlay::sequence<uintV>>(
                num_candidates, [&](size_t ii) {

                  const uintV old_u = mapping.new_to_old[ii];

                  const size_t d = SG.degree(old_u);
                  const uintV* raw = SG.neighbors(old_u);

                  parlay::sequence<uintV> nbrs;

                  for (size_t j = 0; j < d; ++j) {
                    const uintV new_v =
                        mapping.old_to_new[raw[j]];

                    if (new_v !=
                        std::numeric_limits<uintV>::max()) {
                      nbrs.push_back(new_v);
                    }
                  }

                  std::sort(nbrs.begin(), nbrs.end());
                  auto last =
                      std::unique(nbrs.begin(), nbrs.end());
                  nbrs.resize(last - nbrs.begin());

                  return nbrs;
                });

        t2 = ProfileClock::now();

        result = kcore_fixed_sampled::PeelFixedDispatch(
            neighbors, K, impl, min_slack);

        t3 = ProfileClock::now();

      } else {
        t2 = t1;
        t3 = t2;
      }
    }

  }  // Free adjacency and candidate mapping.

  const auto t4 = ProfileClock::now();

  PrintProfile(
      "static", K, use_filter, num_candidates,
      t0, t1, t2, t3, t4, result);

  return result;
}