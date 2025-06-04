#include <parlay/primitives.h>
#include <parlay/sequence.h>

#include <atomic>

#include "../include/temporal_graph.h"

using namespace parlay;

using vertex = int;
using graph = TemporalTimestampGraph<int>;
auto BFS(vertex start, const graph& G) {
  using nested_seq = parlay::sequence<parlay::sequence<vertex>>;
  auto visited = parlay::tabulate<std::atomic<bool>>(
      G.size(), [&](long i) { return (i == start) ? true : false; });

  parlay::sequence<vertex> frontier(1, start);
  nested_seq frontiers;
  while (frontier.size() > 0) {
    frontiers.push_back(frontier);

    // get out edges of the frontier and flatten
    // auto out = flatten(map(frontier, [&](vertex u) { return G[u]; }));

    typename graph::Query q;
    auto out = flatten(map(frontier, [&](vertex u) {
      q.u = u;
      q.t = 0;
      auto adj = G.GetEdges(q);
      return parlay::map(adj, [&](typename graph::Edge& e) { return e.v; });
    }));

    // keep the v that succeed in setting the visited array
    frontier = filter(out, [&](vertex v) {
      bool expected = false;
      return (!visited[v]) &&
             visited[v].compare_exchange_strong(expected, true);
    });
  }

  return frontiers;
}
