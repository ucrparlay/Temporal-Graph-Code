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
class KCore {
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
  KCore() = delete;
  KCore(const TemporalGraph& _G, Timestamp _start_time, Timestamp _end_time)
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

    parallel_for(0, n, [&](size_t i) {
      auto edges =
          G.GetEdges(i, [&](const Edge& e) { return edge_in_window(e); });
      degree[i] = edges.size();
      alive[i] = true;
    });

    NodeId max_deg = reduce(degree, maxm<NodeId>());
    sequence<sequence<NodeId>> buckets(max_deg + 1);
    for (NodeId i = 0; i < n; i++) {
      buckets[degree[i]].push_back(i);
    }

    size_t processed = 0;
    for (NodeId k = 0; k <= max_deg && processed < n; k++) {
      size_t idx = 0;
      while (idx < buckets[k].size()) {
        NodeId u = buckets[k][idx++];
        if (!alive[u]) {
          continue;
        }
        if (degree[u] != k) {
          buckets[degree[u]].push_back(u);
          continue;
        }

        alive[u] = false;
        coreness[u] = k;
        processed++;

        auto edges =
            G.GetEdges(u, [&](const Edge& e) { return edge_in_window(e); });
        for (const auto& edge : edges) {
          NodeId v = edge.v;
          if (alive[v] && degree[v] > k) {
            degree[v]--;
            buckets[degree[v]].push_back(v);
          }
        }
      }
    }

    return coreness;
  }
};
