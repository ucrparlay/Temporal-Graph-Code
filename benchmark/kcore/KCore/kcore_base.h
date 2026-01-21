#include "include/hashbag.h"
#include "include/graph.h"
#include "include/utils.h"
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

template <class Graph>
class KCore {
  using NodeId = typename Graph::NodeId;
  using EdgeId = typename Graph::EdgeId;
  using Edge = typename Graph::Edge;

  const Graph& G;
  sequence<NodeId> coreness;
  sequence<bool> alive;

 public:
  KCore() = delete;
  explicit KCore(const Graph& _G) : G(_G) {
    size_t n = G.n;
    coreness = sequence<NodeId>::uninitialized(n);
    alive = sequence<bool>::uninitialized(n);
  }

  sequence<NodeId> kcore() {
    size_t n = G.n;
    sequence<NodeId> degree = sequence<NodeId>::uninitialized(n);
    coreness = sequence<NodeId>::uninitialized(n);
    alive = sequence<bool>::uninitialized(n);

    parallel_for(0, n, [&](size_t i) {
      degree[i] = G.offsets[i + 1] - G.offsets[i];
      alive[i] = true;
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
              for (EdgeId e = G.offsets[u]; e < G.offsets[u + 1]; ++e) {
                NodeId v = G.edges[e].v;
                if (exp_core[v] > k + i) {
                  auto [id, succeed] =
                      fetch_and_add_bounded(&exp_core[v], -1, k + i);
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
