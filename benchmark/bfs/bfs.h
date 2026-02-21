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

    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      auto adj = G.GetEdges(u, [&](const auto& e) { return e.temporal_info >= 0; });
      return parlay::map(adj,
                         [&](const typename Graph::Edge& e) { return e.v; });
    }));

    frontier = filter(out, [&](uintV v) {
      bool expected = false;
      return (!visited[v]) &&
             visited[v].compare_exchange_strong(expected, true);
    });
  }

  return frontiers;
}

// ------------------------------------------------------------
// BFS core: all BFS variants share the same frontier build.
// Differences only come from neighbor enumeration.
// ------------------------------------------------------------
template <typename NeighborEnum>
size_t BFSCore(uintV source, uintV n, NeighborEnum enum_neighbors) {
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  const size_t P = (size_t)parlay::num_workers();

  while (!frontier.empty()) {
    parlay::sequence<parlay::sequence<uintV>> local(P);

    parlay::parallel_for(0, frontier.size(), [&](size_t i) {
      uintV u = frontier[i];
      size_t tid = (size_t)parlay::worker_id();
      auto& buf = local[tid];

      enum_neighbors(u, [&](uintV v) {
        bool expected = false;
        if (!visited[v].load(std::memory_order_relaxed) &&
            visited[v].compare_exchange_strong(expected, true,
                                               std::memory_order_relaxed)) {
          buf.push_back(v);
        }
      });
    });

    size_t total = 0;
    for (size_t t = 0; t < P; t++) total += local[t].size();

    parlay::sequence<uintV> next =
        parlay::sequence<uintV>::uninitialized(total);
    parlay::sequence<size_t> offs(P + 1);
    offs[0] = 0;
    for (size_t t = 0; t < P; t++) offs[t + 1] = offs[t] + local[t].size();

    parlay::parallel_for(0, P, [&](size_t t) {
      size_t w = offs[t];
      auto& buf = local[t];
      for (size_t j = 0; j < buf.size(); j++) next[w + j] = buf[j];
    });

    frontier = std::move(next);
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}


template <typename NeighborCount, typename NeighborFill>
size_t BFSCore_Flattened(uintV source, uintV n,
                         NeighborCount count_neighbors,
                         NeighborFill fill_neighbors) {
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    const size_t F = frontier.size();

    // Pass A: count degrees for each frontier vertex
    parlay::sequence<size_t> deg(F);
    parlay::parallel_for(0, F, [&](size_t i) {
      deg[i] = count_neighbors(frontier[i]);
    });

    // Prefix sum offsets (swap to parlay::scan if needed)
    parlay::sequence<size_t> offsets(F + 1);
    offsets[0] = 0;
    for (size_t i = 0; i < F; i++) offsets[i + 1] = offsets[i] + deg[i];

    // Allocate flat neighbor buffer
    parlay::sequence<uintV> flat =
        parlay::sequence<uintV>::uninitialized(offsets[F]);

    // Pass B: fill neighbors into flat
    parlay::parallel_for(0, F, [&](size_t i) {
      uintV u = frontier[i];
      uintV* out = flat.begin() + offsets[i];
      fill_neighbors(u, out);  // must write exactly deg[i] items
    });

    // Filter by CAS -> next frontier
    auto next = parlay::filter(flat, [&](uintV v) {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return true;
      }
      return false;
    });

    frontier = std::move(next);
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}
