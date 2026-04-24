#pragma once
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

template <typename NeighborEnum>
size_t BFSCore(uintV source, uintV n, NeighborEnum enum_neighbors) {
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  constexpr size_t kBlockSize = 256;  

  while (!frontier.empty()) {
    size_t num_blocks = (frontier.size() + kBlockSize - 1) / kBlockSize;

    auto block_out = parlay::tabulate(num_blocks, [&](size_t b) {
      size_t l = b * kBlockSize;
      size_t r = std::min(frontier.size(), l + kBlockSize);

      parlay::sequence<uintV> out;

      out.reserve((r - l) * 8);

      for (size_t i = l; i < r; ++i) {
        uintV u = frontier[i];

        enum_neighbors(u, [&](uintV v) {
          bool expected = false;
          if (visited[v].compare_exchange_strong(
                  expected, true, std::memory_order_relaxed)) {
            out.push_back(v);
          }
        });
      }
      return out;
    });

    frontier = parlay::flatten(block_out);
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
    parlay::sequence<size_t> offsets(F+1);
    offsets[0] = 0;
    parlay::parallel_for(0, F, [&](size_t i) {
      offsets[i+1] = count_neighbors(frontier[i]);
    });

    parlay::scan_inclusive_inplace(offsets);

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
