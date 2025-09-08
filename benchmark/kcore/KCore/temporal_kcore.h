#ifndef TEMPORAL_KCORE_H
#define TEMPORAL_KCORE_H

#include <algorithm>
#include <set>

#include "include/hashbag.h"
#include "include/temporal_edge.h"
#include "include/temporal_graph.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

template <typename E, typename EV>
inline pair<E, bool> fetch_and_add_bounded(E* a, EV b, E k) {
  volatile E newV, oldV;
  bool c = false;
  do {
    oldV = *a;
    newV = oldV + b;
  } while (oldV > k && !(c = atomic_compare_and_swap(a, oldV, newV)));
  return make_pair(oldV, c);
}

template <class TemporalGraph>
class TemporalKCore {
  using NodeId = uintV;
  using EdgeId = uint64_t;
  using Edge = typename TemporalGraph::Edge;
  using TimeInterval = std::pair<uintT, uintT>;

  // tunable parameters
  static constexpr bool enable_sampling = true;
  static constexpr bool enable_local_queue = true;
  static constexpr uint32_t log2_single_buckets = 3;
  static constexpr uint32_t num_intermediate_buckets = 6;
  static constexpr uint32_t sample_threshold = 2000;
  static constexpr size_t BLOCK_SIZE = 128;
  static constexpr double init_reduce_ratio = 0.1;
  static constexpr uint32_t log2_error_factor = 32;
  static constexpr uint32_t local_queue_size = 128;
  static constexpr double bias_factor = 0.5;
  static constexpr double error_rate_tolerance = 0.0000000001;

  // other parameters
  static constexpr uint32_t num_single_buckets = 1 << log2_single_buckets;
  static constexpr uint32_t bucket_mask = num_single_buckets - 1;
  static constexpr uint32_t stride = num_single_buckets
                                     << num_intermediate_buckets;
  static constexpr uint32_t exp_hits =
      log2_error_factor / (init_reduce_ratio * init_reduce_ratio);

  const TemporalGraph& G;
  TimeInterval time_window;
  sequence<hashbag<NodeId>> buckets;
  sequence<NodeId> frontier;
  sequence<NodeId> coreness;
  sequence<bool> alive;
  sequence<bool> sample_mode;
  sequence<Sampler> samplers;
  hashbag<NodeId> counting_bag;

 public:
  TemporalKCore() = delete;
  TemporalKCore(const TemporalGraph& _G, TimeInterval _time_window)
      : G(_G), time_window(_time_window), counting_bag(G.num_vertices()) {
    size_t n = G.num_vertices();
    buckets = sequence<hashbag<NodeId>>(
        num_single_buckets + num_intermediate_buckets, hashbag<NodeId>(n));
    frontier = sequence<NodeId>::uninitialized(n);
    coreness = sequence<NodeId>::uninitialized(n);
    alive = sequence<bool>::uninitialized(n);
    sample_mode = sequence<bool>::uninitialized(n);
    samplers = sequence<Sampler>::uninitialized(n);
  }

  // Check if an edge exists in the given time window
  bool edge_exists_in_time_window(NodeId /* u */, NodeId /* v */,
                                  const Edge& edge) const {
    // For TemporalEdge<int, uintT>, temporal_info is just uintT
    return edge.temporal_info >= time_window.first &&
           edge.temporal_info <= time_window.second;
  }

  // Get neighbors of a node that exist in the time window
  sequence<NodeId> get_temporal_neighbors(NodeId u) const {
    auto edges = G.GetEdges(u);
    sequence<NodeId> neighbors;

    for (const auto& edge : edges) {
      if (edge_exists_in_time_window(u, edge.v, edge)) {
        neighbors.push_back(edge.v);
      }
    }

    return neighbors;
  }

  // Count temporal degree of a node (number of neighbors in time window)
  NodeId count_temporal_degree(NodeId u) const {
    auto edges = G.GetEdges(u);
    NodeId degree = 0;

    for (const auto& edge : edges) {
      if (edge_exists_in_time_window(u, edge.v, edge)) {
        degree++;
      }
    }

    return degree;
  }

  // Initialize coreness values based on temporal degrees
  void initialize_temporal_coreness() {
    size_t n = G.num_vertices();
    parallel_for(0, n, [&](size_t i) {
      coreness[i] = count_temporal_degree(i);
      alive[i] = true;
    });
  }

  // Set sampler for a vertex
  void set_sampler(NodeId v, NodeId k) {
    if (coreness[v] * init_reduce_ratio >= sample_threshold &&
        k < coreness[v] * init_reduce_ratio * bias_factor &&
        exp_hits < (coreness[v] - k) * (1 - init_reduce_ratio)) {
      sample_mode[v] = true;
      size_t modified_exp_hits = log2_error_factor *
                                 parlay::log2_up((int)((coreness[v] - k))) *
                                 parlay::log2_up((int)((coreness[v] - k))) / 2;
      double sample_rate =
          modified_exp_hits / ((1 - init_reduce_ratio) * coreness[v]);
      samplers[v].reset(modified_exp_hits, sample_rate);
    } else {
      sample_mode[v] = false;
    }
  }

  // Add vertex to appropriate bucket
  void add_to_bucket(NodeId u, NodeId d, NodeId base_k) {
    if (d < base_k || d > (base_k | (stride - 1))) {
      return;
    }
    if (d < base_k + num_single_buckets) {
      buckets[d & bucket_mask].insert(u);
    } else {
      buckets[num_single_buckets + ((d - base_k) >> log2_single_buckets)]
          .insert(u);
    }
  }

  // Process a single bucket
  size_t process_bucket(size_t bucket_id, NodeId base_k, size_t max_work) {
    auto& bucket = buckets[bucket_id];

    // Pack the bucket to get all elements
    auto elements = bucket.pack();
    if (elements.size() == 0) return 0;

    size_t work = 0;
    size_t processed = 0;

    for (NodeId u : elements) {
      if (work >= max_work) break;
      if (!alive[u]) continue;

      alive[u] = false;
      work++;
      processed++;

      // Get temporal neighbors and update their degrees
      auto neighbors = get_temporal_neighbors(u);

      for (NodeId v : neighbors) {
        if (!alive[v]) continue;

        // Decrement degree and potentially move to new bucket
        NodeId old_degree = coreness[v];
        if (old_degree > 0) {
          coreness[v]--;
          if (coreness[v] < base_k) {
            // Remove from current bucket if it exists by clearing all buckets
            for (size_t i = 0; i < buckets.size(); i++) {
              buckets[i].clear();
            }
          } else {
            // Move to appropriate bucket
            add_to_bucket(v, coreness[v], base_k);
          }
        }
      }
    }

    return processed;
  }

  // Main temporal k-core computation
  sequence<NodeId> compute_temporal_kcore() {
    initialize_temporal_coreness();

    NodeId max_degree = reduce(coreness, maxm<NodeId>());
    NodeId k = 0;

    while (k <= max_degree) {
      // Add vertices to appropriate buckets
      size_t n = G.num_vertices();
      parallel_for(0, n, [&](size_t i) {
        if (alive[i] && coreness[i] >= k) {
          add_to_bucket(i, coreness[i], k);
        }
      });

      // Process buckets
      size_t total_processed = 0;
      size_t max_work = n / 10;  // Process up to 10% of vertices per iteration

      for (size_t bucket_id = 0; bucket_id < buckets.size(); bucket_id++) {
        total_processed +=
            process_bucket(bucket_id, k, max_work - total_processed);
        if (total_processed >= max_work) break;
      }

      if (total_processed == 0) break;

      k++;
    }

    return coreness;
  }

  // Get the time window
  TimeInterval get_time_window() const { return time_window; }

  // Set a new time window and recompute
  void set_time_window(TimeInterval new_time_window) {
    time_window = new_time_window;
    // Reset state
    size_t n = G.num_vertices();
    parallel_for(0, n, [&](size_t i) { alive[i] = true; });
    // Clear all buckets
    for (auto& bucket : buckets) {
      bucket.clear();
    }
  }
};

#endif  // TEMPORAL_KCORE_H
