#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include <atomic>

#include "debug.h"
#include "temporal_graph.h"

template <typename Graph>
auto BFS(uintV start, const Graph& G) {
  using nested_seq = parlay::sequence<parlay::sequence<uintV>>;
  auto visited = parlay::tabulate<std::atomic<bool>>(
      G.num_vertices(),
      [start](long i) { return (i == start) ? true : false; });

  parlay::sequence<uintV> frontier(1, start);
  nested_seq frontiers;
  while (frontier.size() > 0) {
    frontiers.push_back(frontier);

    // get out edges of the frontier and flatten
    // auto out = flatten(map(frontier, [&](vertex u) { return G[u]; }));

    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      auto adj =
          G.GetEdges(u, [&](const auto& e) { return e.temporal_info >= 0; });
      return parlay::map(adj,
                         [&](const typename Graph::Edge& e) { return e.v; });
    }));

    // keep the v that succeed in setting the visited array
    frontier = filter(out, [&](uintV v) {
      bool expected = false;
      return (!visited[v]) &&
             visited[v].compare_exchange_strong(expected, true);
    });
  }

  return frontiers;
}
