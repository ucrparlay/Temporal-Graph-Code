#include "include/hashbag.h"
#include "include/temporal_graph.h"
#include "include/utils.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

template <typename E, typename EV>
inline pair<E, bool> fetch_and_add_bounded_otf(E* a, EV b, E k) {
  volatile E newV, oldV;
  bool c = false;
  do {
    oldV = *a;
    newV = oldV + b;
  } while (oldV > k && !(c = atomic_compare_and_swap(a, oldV, newV)));
  return make_pair(oldV, c);
}

template <class TemporalGraph>
class KCoreOTF {
  using NodeId = uintV;
  using EdgeId = uint64_t;
  using Edge = typename TemporalGraph::Edge;
  using Timestamp = uintT;

  const TemporalGraph& G;
  Timestamp start_time;
  Timestamp end_time;
  sequence<NodeId> coreness;
  sequence<bool> alive;

 public:
  KCoreOTF() = delete;
  KCoreOTF(const TemporalGraph& _G, Timestamp _start_time, Timestamp _end_time)
      : G(_G), start_time(_start_time), end_time(_end_time) {
    size_t n = G.num_vertices();
    coreness = sequence<NodeId>::uninitialized(n);
    alive = sequence<bool>::uninitialized(n);
  }

  bool edge_in_window(const Edge& e) const {
    return e.temporal_info >= start_time && e.temporal_info <= end_time;
  }

  sequence<NodeId> kcore() {
    size_t n = G.num_vertices();
    sequence<NodeId> degree = sequence<NodeId>::uninitialized(n);
    coreness = sequence<NodeId>::uninitialized(n);
    alive = sequence<bool>::uninitialized(n);

    sequence<EdgeId> offsets(n + 1);
    parallel_for(0, n, [&](size_t i) {
      auto edges = G.GetEdges(i);
      NodeId count = 0;
      for (const auto& edge : edges) {
        if (edge_in_window(edge)) {
          count++;
        }
      }
      degree[i] = count;
      alive[i] = true;
    });
    offsets[0] = 0;
    for (size_t i = 0; i < n; ++i) {
      offsets[i + 1] = offsets[i] + degree[i];
    }
    sequence<NodeId> neighbors(offsets[n]);
    parallel_for(0, n, [&](size_t i) {
      auto edges = G.GetEdges(i);
      EdgeId idx = offsets[i];
      for (const auto& edge : edges) {
        if (edge_in_window(edge)) {
          neighbors[idx++] = edge.v;
        }
      }
    });

    size_t num_buckets = 16;
    auto buckets = sequence<hashbag<NodeId>>(num_buckets, hashbag<NodeId>(n));
    auto frontier = sequence<NodeId>::uninitialized(n);
    auto exp_core = degree;
    NodeId max_deg = reduce(make_slice(exp_core), maxm<NodeId>());
    NodeId max_core = 0;

    for (NodeId k = 0; k <= max_deg; k += num_buckets) {
      for (size_t i = 0; i < num_buckets; i++) {
        buckets[i].clear();
      }
      NodeId cur_max_deg = 0;
      parallel_for(0, n, [&](size_t i) {
        write_max(&cur_max_deg, exp_core[i]);
        if (exp_core[i] >= k && exp_core[i] < k + num_buckets) {
          buckets[exp_core[i] - k].insert(i);
        }
      });
      if (cur_max_deg < k) {
        break;
      }
      for (NodeId i = 0; i < num_buckets; i++) {
        auto size = buckets[i].pack_into(make_slice(frontier));
        while (size) {
          parallel_for(0, size, [&](size_t j) {
            auto u = frontier[j];
            if (exp_core[u] == k + i) {
              write_max(&max_core, k + i);
              for (EdgeId e = offsets[u]; e < offsets[u + 1]; ++e) {
                NodeId v = neighbors[e];
                if (exp_core[v] > k + i) {
                  auto [id, succeed] =
                      fetch_and_add_bounded_otf(&exp_core[v], -1, k + i);
                  id--;
                  if (succeed && id + 1 > k + i && id < k + num_buckets) {
                    buckets[id - k].insert(v);
                  }
                }
              }
            }
          });
          size = buckets[i].pack_into(make_slice(frontier));
        }
      }
    }

    coreness = exp_core;
    return coreness;
  }
};
