#pragma once

#include <algorithm>
#include <limits>
#include "temporal_edge_map.h"
#include "temporal_graph.h"
#include "temporal_vertex_subset.h"
#include "algorithms/bench_common.h"
#include "algorithms/static/static_common.h"
#include "bfs_core.h"
#include "hashbag.h"
#include <type_traits>

#include <atomic>
#define UINT_E_MAX std::numeric_limits<uintV>::max()
#include "types.h"

struct TemporalBFS_F {
  std::atomic<uintV>* Parents;

  explicit TemporalBFS_F(std::atomic<uintV>* parents)
      : Parents(parents) {}

  inline bool cond(uintV d) const {
    return Parents[d].load(std::memory_order_relaxed) == UINT_E_MAX;
  }

  template <class Edge>
  inline bool updateAtomic(
      uintV s,
      uintV d,
      const Edge& /* edge */) const {

    uintV expected = UINT_E_MAX;

    return Parents[d].compare_exchange_strong(
        expected,
        static_cast<uintV>(s),
        std::memory_order_relaxed,
        std::memory_order_relaxed);
  }
};


template <
    class GraphT,
    class EdgeT = typename GraphT::Edge,
    class PredT = typename GraphT::Predicate>
uint64_t TemporalBFS_LigraStyle(
    uintV start_vertex_id,
    const GraphT& G,
    const std::vector<PredT>& predicates,
    bool count_visited = false) {

  static_assert(
      std::is_same_v<EdgeT, typename GraphT::Edge>,
      "EdgeT must match GraphT::Edge");

  static_assert(
      std::is_same_v<PredT, typename GraphT::Predicate>,
      "PredT must match GraphT::Predicate");

  const size_t n = G.num_vertices();

  // ------------------------------------------------------------

  // Parents

  // ------------------------------------------------------------

  auto* Parents = new std::atomic<uintV>[n];

  parlay::parallel_for(
      0,
      n,
      [&](size_t i) {
        Parents[i].store(
            UINT_E_MAX,
            std::memory_order_relaxed);
      });

  Parents[start_vertex_id].store(

      static_cast<uintV>(start_vertex_id),

      std::memory_order_relaxed);


  TemporalVertexSubset Frontier(

      static_cast<uintV>(n),

      start_vertex_id);

  TemporalEdgeMap<GraphT> edge_map(G);

  TemporalBFS_F bfs_f(Parents);

  //

  // GA.m / 20

  //

  const long threshold =
      static_cast<long>(G.num_edges() / 20);

  while (!Frontier.isEmpty()) {
    TemporalVertexSubset output =
        edge_map.temporalEdgeMap(

            Frontier,

            predicates,

            bfs_f,

            threshold);

    Frontier = std::move(output);

  }

  uint64_t visited_vertices = 0;

  if (count_visited) {

    for (size_t i = 0; i < n; ++i) {

      if (Parents[i].load(std::memory_order_relaxed)

          != UINT_E_MAX) {

        ++visited_vertices;

      }

    }

  }

  delete[] Parents;

  return visited_vertices;

}

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS(
    uintV source,
    const GraphT& G,
    const std::vector<PredT>& preds,
    bool enable_pull = false,
    size_t sparse_threshold = 20) {

  const uintV n = G.num_vertices();
  if (source >= n) return 0;
  if (n == 0) return 0;

  constexpr uintV INF = std::numeric_limits<uintV>::max();

  auto dist = parlay::sequence<uintV>(n, INF);
  dist[source] = 0;

  VertexSet frontier(1, source);

  // Reused by every push round. At most n vertices can be inserted because
  // dist CAS guarantees that every vertex is successfully discovered once.
  hashbag<uintV> next_bag(std::max<size_t>((size_t)n, 1));

  // Temporary storage used by hashbag::pack_into().
  auto packed_frontier =
      parlay::sequence<uintV>::uninitialized((size_t)n);

  size_t visited_cnt = 1;
  uintV level = 0;

  while (!frontier.empty()) {
    const uintV next_level = level + 1;

    /*
     * Same high-level heuristic:
     *     sparse iff frontier_size * sparse_threshold < n
     * Avoid multiplication overflow by rewriting it as a division.
     */
    const size_t dense_cutoff =
        ((size_t)n + sparse_threshold - 1) / sparse_threshold;

    const bool use_push =
        !enable_pull || frontier.size() < dense_cutoff;

    VertexSet next;

    if (use_push) {
      // Sparse top-down / push

      next_bag.clear();

      parlay::parallel_for(
          0, frontier.size(),
          [&](size_t i) {
            const uintV u = frontier[i];

            G.for_each_edge(
                u, preds,
                [&](const EdgeT& e) {
                  const uintV v = e.v;

                  // Optional robustness against malformed graph data.
                  if (v >= n) return;

                  if (dist[v] == INF &&
                      atomic_compare_and_swap(
                          &dist[v], INF, next_level)) {
                    next_bag.insert(v);
                  }
                });
          });

      const size_t next_size =
          next_bag.pack_into(parlay::make_slice(packed_frontier));

      // Materialize only the successfully discovered vertices.
      next = parlay::tabulate<uintV>(
          next_size,
          [&](size_t i) {
            return packed_frontier[i];
          });

    } else {

      auto candidates =
          parlay::tabulate<uintV>(
              (size_t)n,
              [&](size_t vv) -> uintV {
                const uintV v = (uintV)vv;

                if (dist[v] != INF) {
                  return kNoVertex;
                }

                bool found_parent = false;

                G.for_each_edge(
                    v, preds,
                    [&](const EdgeT& e) {
                      if (found_parent) return;

                      const uintV u = e.v;
                      if (u < n && dist[u] == level) {
                        found_parent = true;
                      }
                    });

                if (found_parent) {
                  /*
                   * Each parlay iteration owns exactly one v, so no other
                   * iteration writes dist[v] in this pull round.
                   */
                  dist[v] = next_level;
                  return v;
                }

                return kNoVertex;
              });

      next = parlay::filter(
          candidates,
          [](uintV v) {
            return v != kNoVertex;
          });
    }

    visited_cnt += next.size();
    frontier = std::move(next);
    level = next_level;
  }

  return visited_cnt;
}

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS_old(uintV source, const GraphT& G,
                   const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto edge_sets = G.vertex_map(frontier, [&](uintV u) {
      return G.get_edges(u, preds);
    });
    auto all_edges = parlay::flatten(edge_sets);

    auto candidates = G.edge_map(all_edges, [&](const EdgeT& e) -> uintV {
      bool expected = false;
      if (!visited[e.v].load(std::memory_order_relaxed) &&
          visited[e.v].compare_exchange_strong(expected, true,
                                               std::memory_order_relaxed)) {
        return e.v;
      }
      return kNoVertex;
    });

    frontier = parlay::filter(candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

template <class GraphT, class EdgeT, class PredT>
size_t TemporalBFS_StreamingHybrid(uintV source, const GraphT& G,
                                   const std::vector<PredT>& preds,
                                   int64_t degree_threshold_flag=256) {
  const uintV n = G.num_vertices();
  if (source >= n) return 0;

  const bool always_use_foreach = (degree_threshold_flag < 0);
  const size_t thr = always_use_foreach ? 0 : (size_t)degree_threshold_flag;

  auto enum_neighbors = [&](uintV u, auto&& emit) {
    const auto& all = G.get_edges_ref(u);
    if (!always_use_foreach && all.size() <= thr) {
      for (const auto& e : all) {
        if (MatchAllPredicates(preds, e)) emit(e.v);
      }
    } else {
      G.for_each_edge(u, preds, [&](const EdgeT& e) { emit(e.v); });
    }
  };

  return BFSCore(source, n, enum_neighbors);
}


// Direction-optimizing (Beamer / PASGAL-style) BFS on the symmetrized static
// CSR. Returns the number of vertices reachable from `source` (incl. itself).
//
// Each level runs either top-down (push: scan out-edges of the frontier) or
// bottom-up (pull: every unvisited vertex looks for a neighbour already at the
// current level), picked by the frontier-size heuristic PASGAL uses
// (sparse iff frontier_size * SPARSE_TH < n). The extracted graph is symmetric
// (bidirectional=true), so SG.neighbors() is both the out- and in-adjacency.
//
// `dist[v]` holds the BFS level (UINT32_MAX = unvisited). A vertex is "in the
// current frontier" iff dist[v] == level, which is what the pull step tests —
// no separate frontier bitmap needed. Within a level the algorithm is either
// fully push or fully pull, so the only concurrent writes are the lock-free
// claims (CAS in push; single-owner store in pull), both race-free.
size_t StaticBFS(uintV source, const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (source >= n) return 0;

  constexpr uintV INF = std::numeric_limits<uintV>::max();
  constexpr size_t SPARSE_TH = 20;  // sparse iff frontier_size * 20 < n

  auto dist = parlay::sequence<uintV>(n, INF);
  dist[source] = 0;
  VertexSet frontier(1, source);
  size_t visited_cnt = 1;
  uintV level = 0;

  while (!frontier.empty()) {
    const uintV next_level = level + 1;
    VertexSet next;

    if (frontier.size() * SPARSE_TH < (size_t)n) {
      // ---- top-down (push) ----
      auto cand = parlay::flatten(parlay::map(frontier, [&](uintV u) {
        const size_t deg = SG.degree(u);
        const uintV* nbrs = SG.neighbors(u);
        return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
          uintV v = nbrs[i];
          if (dist[v] == INF &&
              atomic_compare_and_swap(&dist[v], INF, next_level)) {
            return v;
          }
          return kNoVertex;
        });
      }));
      next = parlay::filter(cand, [](uintV v) { return v != kNoVertex; });
    } else {
      // ---- bottom-up (pull) ----
      auto cand = parlay::tabulate<uintV>(n, [&](size_t vv) -> uintV {
        uintV v = (uintV)vv;
        if (dist[v] != INF) return kNoVertex;
        const size_t deg = SG.degree(v);
        const uintV* nbrs = SG.neighbors(v);
        for (size_t i = 0; i < deg; ++i) {
          if (dist[nbrs[i]] == level) {
            dist[v] = next_level;  // single owner (index v) writes this cell
            return v;
          }
        }
        return kNoVertex;
      });
      next = parlay::filter(cand, [](uintV v) { return v != kNoVertex; });
    }

    visited_cnt += next.size();
    frontier = std::move(next);
    level = next_level;
  }

  return visited_cnt;
}

// Full PASGAL BFS engine (ucrparlay/PASGAL src/BFS/bfs.h) ported to the
// benchmark's StaticGraph CSR. Beyond the direction switching that StaticBFS
// already has, this keeps PASGAL's remaining machinery:
//   - sampled frontier-size estimation (1024 random probes) instead of exact
//     frontier materialization to pick sparse vs dense per round;
//   - lock-free hashbags to collect the sparse frontier (no flatten+filter);
//   - per-task local queues (128 slots) when the frontier grows slowly, so a
//     task chases its own discoveries without global synchronization;
//   - write_min relaxation with O(log n) distance-range bags: vertices may be
//     relaxed more than once and rounds are not strictly level-synchronous;
//   - dense rounds keep only the in_frontier bitmap; the bitmap is packed
//     back into bags (dense2sparse) only when switching back to sparse.
// The extracted CSR is symmetric (bidirectional=true), so SG.neighbors() is
// used both as out-adjacency (push) and in-adjacency (pull), exactly like
// PASGAL's G / GT pair on a symmetric input.
//
// Construct once per extracted window (allocation outside the timed rounds,
// matching PASGAL's own benchmark harness); bfs() re-initializes all state,
// so one engine can run many sources/rounds.
class StaticBFSPasgalEngine {
  using NodeId = uintV;

  static constexpr NodeId DIST_MAX = std::numeric_limits<NodeId>::max();
  static constexpr size_t LOCAL_QUEUE_SIZE = 128;
  static constexpr size_t BLOCK_SIZE = 1024;
  static constexpr size_t NUM_SAMPLES = 1024;
  static constexpr size_t SPARSE_TH = 20;
  static constexpr size_t GROWTH_FACTOR = 10;

  const StaticGraph& G;
  const int LOG2N;
  const size_t num_bags;
  size_t round;
  parlay::sequence<hashbag<NodeId>> bags;
  parlay::sequence<NodeId> frontier;
  parlay::sequence<NodeId> dist;
  parlay::sequence<int> bag_id;
  parlay::sequence<std::atomic<bool>> in_frontier;
  bool sparse;
  bool use_local_queue;
  uint32_t sample_seed = 951;  // member (not static) so engines are independent

  void add_to_frontier(NodeId v) {
    if (sparse) {
      int id = dist[v] == 0 ? 0 : (int)parlay::log2_up(dist[v]);
      if (in_frontier[v] == false) {
        in_frontier[v] = true;
        write_min(&bag_id[v], id);
        bags[id % num_bags].insert(v);
      } else {
        if (write_min(&bag_id[v], id)) {
          bags[id % num_bags].insert(v);
        }
      }
    } else {
      in_frontier[v] = true;
    }
  }

  size_t estimate_size() {
    size_t hits = 0;
    for (size_t i = 0; i < NUM_SAMPLES; i++) {
      NodeId u = parlay::hash32(sample_seed) % G.n;
      if (dist[u] == round) {
        hits++;
      }
      sample_seed++;
    }
    return hits * (size_t)G.n / NUM_SAMPLES;
  }

  void visit_neighbors_parallel(NodeId u) {
    parlay::parallel_for(
        G.offsets[u], G.offsets[u + 1],
        [&](size_t i) {
          NodeId v = G.edges[i];
          if (write_min(&dist[v], NodeId(dist[u] + 1))) {
            add_to_frontier(v);
          }
        },
        BLOCK_SIZE);
  }

  void visit_neighbors_sequential(NodeId u, NodeId* local_queue, size_t& rear) {
    for (size_t i = G.offsets[u]; i < G.offsets[u + 1]; i++) {
      NodeId v = G.edges[i];
      if (write_min(&dist[v], NodeId(dist[u] + 1))) {
        if (rear < LOCAL_QUEUE_SIZE) {
          local_queue[rear++] = v;
        } else {
          add_to_frontier(v);
        }
      }
    }
  }

  void dense2sparse() {
    for (size_t i = 0; i < num_bags; i++) {
      bags[i].clear();
    }
    parlay::parallel_for(0, G.n, [&](size_t i) {
      if (in_frontier[i]) {
        size_t id = parlay::log2_up(dist[i]);
        bags[id % num_bags].insert((NodeId)i);
      }
    });
  }

  void sparse_relax(size_t id, size_t frontier_size) {
    parlay::parallel_for(0, frontier_size, [&](size_t i) {
      NodeId f = frontier[i];
      in_frontier[f] = false;
      if (id == 0 || id == parlay::log2_up(dist[f])) {
        if (use_local_queue) {
          NodeId local_queue[LOCAL_QUEUE_SIZE];
          size_t front = 0, rear = 0;
          local_queue[rear++] = f;
          while (front < rear) {
            NodeId u = local_queue[front++];
            size_t deg = G.offsets[u + 1] - G.offsets[u];
            if (deg < BLOCK_SIZE) {
              visit_neighbors_sequential(u, local_queue, rear);
            } else {
              visit_neighbors_parallel(u);
            }
          }
        } else {
          visit_neighbors_parallel(f);
        }
      }
    });
  }

  void dense_relax() {
    parlay::parallel_for(0, G.n, [&](size_t uu) {
      NodeId u = (NodeId)uu;
      if (dist[u] > round + 1) {
        const size_t deg = G.degree(u);
        const NodeId* nbrs = G.neighbors(u);
        for (size_t j = 0; j < deg; j++) {
          NodeId v = nbrs[j];
          if (dist[v] != DIST_MAX && dist[u] > dist[v] + 1) {
            dist[u] = dist[v] + 1;
            in_frontier[u].store(true, std::memory_order_relaxed);
            if (dist[v] == round) {
              break;
            }
          }
        }
      } else if (dist[u] <= round) {
        in_frontier[u].store(false, std::memory_order_relaxed);
      }
    });
  }

  bool if_sparse(size_t frontier_size) {
    return frontier_size * SPARSE_TH < (size_t)G.n;
  }

 public:
  StaticBFSPasgalEngine() = delete;
  explicit StaticBFSPasgalEngine(const StaticGraph& SG)
      : G(SG),
        LOG2N((int)parlay::log2_up(std::max<size_t>((size_t)SG.n, 2))),
        num_bags(parlay::log2_up(LOCAL_QUEUE_SIZE) + 2) {
    bags = parlay::sequence<hashbag<NodeId>>(
        num_bags, hashbag<NodeId>(std::max<size_t>((size_t)G.n, 1)));
    frontier = parlay::sequence<NodeId>::uninitialized(G.n);
    dist = parlay::sequence<NodeId>::uninitialized(G.n);
    bag_id = parlay::sequence<int>::uninitialized(G.n);
    in_frontier = parlay::tabulate<std::atomic<bool>>(
        G.n, [](long) { return false; });
  }

  // Runs a full BFS from `s`; returns the number of reached vertices
  // (incl. the source), matching the other StaticBFS_* return convention.
  size_t bfs(NodeId s) {
    if (s >= G.n) return 0;

    parlay::parallel_for(0, G.n, [&](size_t i) {
      in_frontier[i] = false;
      dist[i] = DIST_MAX;
      bag_id[i] = LOG2N;
    });

    sparse = true;
    use_local_queue = false;
    dist[s] = 0;
    add_to_frontier(s);

    round = 0;
    size_t prev_size = 0;
    bool dense = false;
    for (int i = 0; i <= LOG2N; i++) {
      if (i != 0) {
        round = std::max(round, ((size_t)1 << (i - 1)) + 1);
      }
      while (true) {
        size_t approx_size = estimate_size();
        if (if_sparse(approx_size)) {
          if (dense) {
            dense2sparse();
          }
          sparse = true;
          size_t frontier_size =
              bags[i % num_bags].pack_into(parlay::make_slice(frontier));
          use_local_queue = (frontier_size <= prev_size * GROWTH_FACTOR);
          prev_size = frontier_size;
          if (!frontier_size) {
            break;
          }
          sparse_relax(i, frontier_size);
          dense = false;
          round++;
        } else {
          sparse = false;
          dense_relax();
          dense = true;
          round++;
          prev_size = approx_size;
        }
      }
    }

    auto reached = parlay::delayed_seq<size_t>(
        G.n, [&](size_t i) { return dist[i] != DIST_MAX ? size_t(1) : size_t(0); });
    return parlay::reduce(reached);
  }
};

// Original parallel push BFS (kept for A/B verification / fallback).
inline size_t StaticBFS_Simple(uintV source, const StaticGraph& SG) {
  uintV n = SG.num_vertices();
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  VertexSet frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = SG.degree(u);
          const uintV* nbrs = SG.neighbors(u);
          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            bool expected = false;
            if (!visited[v].load(std::memory_order_relaxed) &&
                visited[v].compare_exchange_strong(expected, true,
                                                   std::memory_order_relaxed)) {
              return v;
            }
            return kNoVertex;
          });
        }));

    frontier = parlay::filter(next_candidates,
                              [](uintV v) { return v != kNoVertex; });
    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

// Static BFS on CSR snapshot (outgoing adjacency).
template <class CSR>
size_t StaticBFS_Streaming(uintV source, const CSR& csr) {

  auto enum_neighbors = [&](uintV u, auto&& visit) {
    size_t l = (size_t)csr.offsets[u];
    size_t r = (size_t)csr.offsets[u + 1];
    for (size_t i = l; i < r; i++) visit(csr.edges[i]);
  };

  return BFSCore(source, csr.n, enum_neighbors);
}



static size_t StaticBFS_Serial(uintV source, const StaticGraph& SG) {
  const uintV n = SG.num_vertices();
  if (source >= n) return 0;

  std::vector<uint8_t> visited(n, 0);
  visited[source] = 1;

  std::vector<uintV> frontier;
  std::vector<uintV> next;
  frontier.reserve(1024);
  next.reserve(1024);

  frontier.push_back(source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    next.clear();

    for (uintV u : frontier) {
      const size_t deg = SG.degree(u);
      const uintV* nbrs = SG.neighbors(u);

      for (size_t i = 0; i < deg; ++i) {
        const uintV v = nbrs[i];
        if (!visited[v]) {
          visited[v] = 1;
          next.push_back(v);
          ++visited_cnt;
        }
      }
    }

    frontier.swap(next);
  }

  return visited_cnt;
}



class StaticBFSLigraEngine {
 private:
  static constexpr uintV INF = std::numeric_limits<uintV>::max();

  static constexpr size_t EDGE_THRESHOLD = 20;
  static constexpr size_t VERTEX_THRESHOLD = 20;
  static constexpr size_t PARALLEL_GRAIN = 1024;

  const StaticGraph& G;
  const size_t n;
  const size_t m;

  std::unique_ptr<std::atomic<uintV>[]> dist;

  hashbag<uintV> next_bag;

  parlay::sequence<uintV> packed_frontier;

 public:
  explicit StaticBFSLigraEngine(const StaticGraph& graph)
      : G(graph),
        n(graph.num_vertices()),
        m(graph.edges.size()),
        dist(new std::atomic<uintV>[n]),
        next_bag(std::max<size_t>(n, 1)),
        packed_frontier(
            parlay::sequence<uintV>::uninitialized(n)) {}

  size_t bfs(uintV source) {
    if (source >= n) return 0;

    // Reset distances.
    parlay::parallel_for(
        0, n,
        [&](size_t i) {
          dist[i].store(INF, std::memory_order_relaxed);
        });

    dist[source].store(0, std::memory_order_relaxed);

    parlay::sequence<uintV> frontier(1, source);

    size_t visited_count = 1;
    uintV level = 0;

    while (!frontier.empty()) {
      const uintV next_level = level + 1;

      // Estimate the number of outgoing frontier edges.
      auto degrees = parlay::delayed_seq<size_t>(
          frontier.size(),
          [&](size_t i) {
            return G.degree(frontier[i]);
          });

      const size_t frontier_edges = parlay::reduce(degrees);

      // Ligra-inspired direction switching.
      const bool use_push =
          frontier_edges < std::max<size_t>(m / EDGE_THRESHOLD, 1) ||
          frontier.size() <
              std::max<size_t>(n / VERTEX_THRESHOLD, 1);

      parlay::sequence<uintV> next;

      if (use_push) {
        // ==================================================
        // Sparse push
        // ==================================================
        next_bag.clear();

        parlay::parallel_for(
            0, frontier.size(),
            [&](size_t i) {
              const uintV u = frontier[i];

              const size_t deg = G.degree(u);
              const uintV* nbrs = G.neighbors(u);

              auto process_edge = [&](size_t j) {
                const uintV v = nbrs[j];

                if (dist[v].load(
                        std::memory_order_relaxed) != INF) {
                  return;
                }

                uintV expected = INF;

                if (dist[v].compare_exchange_strong(
                        expected,
                        next_level,
                        std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                  next_bag.insert(v);
                }
              };

              if (deg < PARALLEL_GRAIN) {
                for (size_t j = 0; j < deg; ++j) {
                  process_edge(j);
                }
              } else {
                parlay::parallel_for(
                    0, deg,
                    process_edge,
                    PARALLEL_GRAIN);
              }
            });

        const size_t next_size =
            next_bag.pack_into(
                parlay::make_slice(packed_frontier));

        next = parlay::tabulate<uintV>(
            next_size,
            [&](size_t i) {
              return packed_frontier[i];
            });

      } else {
        // ==================================================
        // Dense pull
        //
        // Requires symmetric CSR.
        // Each destination vertex is owned by one worker.
        // ==================================================

        auto candidates = parlay::tabulate<uintV>(
            n,
            [&](size_t i) -> uintV {
              const uintV v = static_cast<uintV>(i);

              if (dist[v].load(
                      std::memory_order_relaxed) != INF) {
                return INF;
              }

              const size_t deg = G.degree(v);
              const uintV* nbrs = G.neighbors(v);

              for (size_t j = 0; j < deg; ++j) {
                const uintV u = nbrs[j];

                if (dist[u].load(
                        std::memory_order_relaxed) == level) {
                  dist[v].store(
                      next_level,
                      std::memory_order_relaxed);
                  return v;
                }
              }

              return INF;
            });

        next = parlay::filter(
            candidates,
            [&](uintV v) {
              return v != INF;
            });
      }

      visited_count += next.size();
      frontier = std::move(next);
      level = next_level;
    }

    return visited_count;
  }
};

// One-shot interface (includes workspace allocation).
inline size_t StaticBFS_Ligra(
    uintV source,
    const StaticGraph& SG) {
  StaticBFSLigraEngine engine(SG);
  return engine.bfs(source);
}