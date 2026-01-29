// benchmark/interval_graph_bfs.cpp
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "gflags/gflags.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "temporal_interval_graph.h"

using Clock = std::chrono::steady_clock;

DEFINE_uint32(n, 200000, "number of vertices");
DEFINE_uint64(m, 10000000, "number of directed edges");
DEFINE_uint32(tmax, 200000, "time domain is [0, tmax-1]");
DEFINE_uint32(max_len, 10000, "maximum interval length");
DEFINE_uint32(seed, 1, "random seed");

DEFINE_uint32(hot_vertex, 0, "hot vertex id (also BFS source)");
DEFINE_double(hot_frac, 0.3,
              "fraction of edges whose source is hot_vertex during generation");
DEFINE_bool(bidirectional, true,
            "if true, insert reverse edges too (undirected snapshot)");

DEFINE_uint64(q, 50, "number of query time points");
DEFINE_string(pred, "none", "predicate: none | even_v | even_info | v_lt_half");

// Baselines
DEFINE_bool(run_bruteforce_snapshot, true,
            "also run brute-force snapshot build + static BFS baseline");
DEFINE_bool(run_online_bruteforce, true,
            "also run online BFS using brute-force neighbor query");
DEFINE_int64(hybrid_degree_threshold, -1,
             "if >=0, enable ONLINE hybrid BFS: for each expanded u, "
             "brute if outdeg<=thr, else interval-tree");

// Optional: run external Ligra BFS binary on a PBBS AdjacencyGraph snapshot.
// If empty, we don't invoke external Ligra.
DEFINE_string(ligra_bfs_bin, "",
              "path to Ligra BFS binary (optional). If set, we will write a "
              "snapshot in PBBS AdjacencyGraph format and invoke this binary");
DEFINE_string(tmp_snapshot, "/dev/shm/snapshot.adj",
              "where to write the temporary PBBS snapshot for external Ligra");

namespace {

double SecondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
}

template <class CSR>
void WritePbbsAdjacencyGraph(const std::string& path, const CSR& csr) {
  // PBBS AdjacencyGraph format:
  // AdjacencyGraph\n
  // n m\n
  // offsets[0..n-1]\n
  // edges[0..m-1]\n
  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error("failed to open " + path);
  }
  out << "AdjacencyGraph\n";
  out << csr.n << " " << csr.m() << "\n";
  for (uintV u = 0; u < csr.n; u++) {
    out << csr.offsets[u] << (u + 1 == csr.n ? "\n" : " ");
  }
  for (size_t i = 0; i < csr.m(); i++) {
    out << csr.edges[i] << (i + 1 == csr.m() ? "\n" : " ");
  }
}

// Ligra-style frontier BFS on a static CSR snapshot (outgoing adjacency).
// Returns number of visited vertices.
template <class CSR>
size_t StaticBFS(uintV source, const CSR& csr) {
  auto visited = parlay::tabulate<std::atomic<bool>>(
      csr.n, [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      size_t l = csr.offsets[u];
      size_t r = csr.offsets[u + 1];
      parlay::sequence<uintV> nbrs(r - l);
      parlay::parallel_for(0, r - l,
                           [&](size_t i) { nbrs[i] = csr.edges[l + i]; });
      return nbrs;
    }));

    frontier = parlay::filter(out, [&](uintV v) {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return true;
      }
      return false;
    });

    visited_cnt += frontier.size();
  }
  return visited_cnt;
}

// Online BFS via interval-tree stabbing (neighbors at time t).
template <typename Info, typename Pred>
size_t OnlineBFSInterval(uintV source, const TemporalIntervalGraph<Info>& G,
                         uintT t, Pred pred) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;

  auto visited = parlay::tabulate<std::atomic<bool>>(
      G.num_vertices(),
      [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      parlay::sequence<uintV> nbrs;
      G.GetNeighborsAt(u, t, pred, [&](const Edge& e) { nbrs.push_back(e.v); });
      return nbrs;
    }));

    frontier = parlay::filter(out, [&](uintV v) {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return true;
      }
      return false;
    });

    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

// Online BFS via brute-force scan of adjacency lists (neighbors at time t).
template <typename Info, typename Pred>
size_t OnlineBFSBruteforce(uintV source, const TemporalIntervalGraph<Info>& G,
                           uintT t, Pred pred) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;

  auto visited = parlay::tabulate<std::atomic<bool>>(
      G.num_vertices(),
      [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      parlay::sequence<uintV> nbrs;
      G.GetNeighborsAtBruteforce(u, t, pred,
                                 [&](const Edge& e) { nbrs.push_back(e.v); });
      return nbrs;
    }));

    frontier = parlay::filter(out, [&](uintV v) {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return true;
      }
      return false;
    });

    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

// Online BFS via hybrid neighbor query: for each expanded u,
// use brute if outdeg_all(u) <= threshold, else use interval tree.
template <typename Info, typename Pred>
size_t OnlineBFSHybrid(uintV source, const TemporalIntervalGraph<Info>& G,
                       uintT t, Pred pred, size_t degree_threshold) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;

  auto visited = parlay::tabulate<std::atomic<bool>>(
      G.num_vertices(),
      [source](long i) { return (i == (long)source) ? true : false; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto out = parlay::flatten(parlay::map(frontier, [&](uintV u) {
      parlay::sequence<uintV> nbrs;
      G.GetNeighborsAtHybrid(
          u, t, pred, [&](const Edge& e) { nbrs.push_back(e.v); },
          degree_threshold);
      return nbrs;
    }));

    frontier = parlay::filter(out, [&](uintV v) {
      bool expected = false;
      if (!visited[v].load(std::memory_order_relaxed) &&
          visited[v].compare_exchange_strong(expected, true,
                                             std::memory_order_relaxed)) {
        return true;
      }
      return false;
    });

    visited_cnt += frontier.size();
  }

  return visited_cnt;
}

}  // namespace

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  if (FLAGS_n == 0) {
    std::cerr << "--n must be > 0\n";
    return 1;
  }
  if (FLAGS_tmax == 0) {
    std::cerr << "--tmax must be > 0\n";
    return 1;
  }

  using Info = uint32_t;
  using Edge = TemporalIntervalGraph<Info>::Edge;

  const uintV n = static_cast<uintV>(FLAGS_n);
  const uint64_t m = FLAGS_m;
  const uintT tmax = static_cast<uintT>(FLAGS_tmax);
  const uintT max_len = static_cast<uintT>(FLAGS_max_len);
  const uintV hot = static_cast<uintV>(
      std::min<uint32_t>(FLAGS_hot_vertex, (uint32_t)(n - 1)));

  std::mt19937 rng(FLAGS_seed);
  std::uniform_int_distribution<uintV> dist_v(0, n - 1);
  std::uniform_int_distribution<uintT> dist_t(0, tmax - 1);
  std::uniform_int_distribution<uintT> dist_len(0, max_len);
  std::uniform_real_distribution<double> dist_u01(0.0, 1.0);

  // --------- generate edges (style consistent with interval_graph_stress)
  // ----------
  parlay::sequence<Edge> edges;
  edges.reserve(static_cast<size_t>(m));

  auto t_build0 = Clock::now();
  for (uint64_t i = 0; i < m; i++) {
    uintV u = (dist_u01(rng) < FLAGS_hot_frac) ? hot : dist_v(rng);
    uintV v = dist_v(rng);
    uintT st = dist_t(rng);
    uintT ed = st + dist_len(rng);
    if (ed >= tmax) ed = tmax - 1;
    edges.push_back(Edge{u, v, st, ed, static_cast<Info>(i)});
  }

  TemporalIntervalGraph<Info> G(n, edges,
                                /*bidirectional=*/FLAGS_bidirectional);
  auto t_build1 = Clock::now();
  double build_s = SecondsSince(t_build0, t_build1);

  // --------- predicate ----------
  auto pred_none = [](const Edge&) { return true; };
  auto pred_even_v = [](const Edge& e) { return (e.v & 1u) == 0u; };
  auto pred_even_info = [](const Edge& e) { return (e.info & 1u) == 0u; };
  auto pred_v_lt_half = [&](const Edge& e) { return e.v < (n / 2); };

  std::function<bool(const Edge&)> pred_fun;
  if (FLAGS_pred == "none") {
    pred_fun = pred_none;
  } else if (FLAGS_pred == "even_v") {
    pred_fun = pred_even_v;
  } else if (FLAGS_pred == "even_info") {
    pred_fun = pred_even_info;
  } else if (FLAGS_pred == "v_lt_half") {
    pred_fun = pred_v_lt_half;
  } else {
    std::cerr << "Unknown --pred=" << FLAGS_pred << ", using none\n";
    pred_fun = pred_none;
  }

  // --------- sample query times ----------
  const uint64_t q = (FLAGS_q == 0 ? 50 : FLAGS_q);
  std::vector<uintT> ts(q);
  for (uint64_t i = 0; i < q; i++) ts[i] = dist_t(rng);

  const bool do_brute_snapshot = FLAGS_run_bruteforce_snapshot;
  const bool do_online_brute = FLAGS_run_online_bruteforce;
  const bool do_online_hybrid = FLAGS_hybrid_degree_threshold >= 0;
  const size_t hybrid_thr =
      do_online_hybrid ? static_cast<size_t>(FLAGS_hybrid_degree_threshold) : 0;

  // --------- run benchmarks ----------
  double sum_tree_export_s = 0.0;
  double sum_tree_static_s = 0.0;
  double sum_tree_total_s = 0.0;

  double sum_brute_export_s = 0.0;
  double sum_brute_static_s = 0.0;
  double sum_brute_total_s = 0.0;

  double sum_online_tree_s = 0.0;
  double sum_online_brute_s = 0.0;
  double sum_online_hybrid_s = 0.0;

  size_t last_reach_tree_static = 0;
  size_t last_reach_brute_static = 0;
  size_t last_reach_online_tree = 0;
  size_t last_reach_online_brute = 0;
  size_t last_reach_online_hybrid = 0;

  for (uint64_t i = 0; i < q; i++) {
    uintT t = ts[i];

    // (1) interval-tree export CSR (in-memory)
    auto t0 = Clock::now();
    auto csr_tree = G.ExportCSRAt(t, pred_fun);
    auto t1 = Clock::now();
    double tree_export_s = SecondsSince(t0, t1);

    // (2) static BFS on CSR (in-memory)
    auto t2 = Clock::now();
    size_t reach_tree = StaticBFS(hot, csr_tree);
    auto t3 = Clock::now();
    double tree_static_s = SecondsSince(t2, t3);

    // (3) online BFS via interval-tree neighbor queries
    auto t4 = Clock::now();
    size_t reach_online_tree = OnlineBFSInterval(hot, G, t, pred_fun);
    auto t5 = Clock::now();
    double online_tree_s = SecondsSince(t4, t5);

    sum_tree_export_s += tree_export_s;
    sum_tree_static_s += tree_static_s;
    sum_tree_total_s += (tree_export_s + tree_static_s);
    sum_online_tree_s += online_tree_s;

    last_reach_tree_static = reach_tree;
    last_reach_online_tree = reach_online_tree;

    // (4) brute-force export CSR baseline (in-memory) + same StaticBFS
    if (do_brute_snapshot) {
      auto b0 = Clock::now();
      auto csr_brute = G.ExportCSRAtBruteforce(t, pred_fun);
      auto b1 = Clock::now();
      double brute_export_s = SecondsSince(b0, b1);

      auto b2 = Clock::now();
      size_t reach_brute = StaticBFS(hot, csr_brute);
      auto b3 = Clock::now();
      double brute_static_s = SecondsSince(b2, b3);

      sum_brute_export_s += brute_export_s;
      sum_brute_static_s += brute_static_s;
      sum_brute_total_s += (brute_export_s + brute_static_s);
      last_reach_brute_static = reach_brute;
    }

    // (5) online hybrid BFS baseline (per-vertex switching at expansion time)
    if (do_online_hybrid) {
      auto h0 = Clock::now();
      size_t reach_h = OnlineBFSHybrid(hot, G, t, pred_fun, hybrid_thr);
      auto h1 = Clock::now();
      double online_hybrid_s = SecondsSince(h0, h1);
      sum_online_hybrid_s += online_hybrid_s;
      last_reach_online_hybrid = reach_h;
    }

    // (6) optional online brute-force BFS
    if (do_online_brute) {
      auto ob0 = Clock::now();
      size_t reach_ob = OnlineBFSBruteforce(hot, G, t, pred_fun);
      auto ob1 = Clock::now();
      double online_brute_s = SecondsSince(ob0, ob1);
      sum_online_brute_s += online_brute_s;
      last_reach_online_brute = reach_ob;
    }

    // Optional external Ligra invocation (only when you pass --ligra_bfs_bin).
    // This WILL write a snapshot file and includes parse time in ligra_run_s.
    if (!FLAGS_ligra_bfs_bin.empty()) {
      auto tw0 = Clock::now();
      WritePbbsAdjacencyGraph(FLAGS_tmp_snapshot, csr_tree);
      auto tw1 = Clock::now();
      double write_s = SecondsSince(tw0, tw1);

      std::string cmd = "\"" + FLAGS_ligra_bfs_bin + "\" ";
      if (FLAGS_bidirectional) cmd += "-s ";
      cmd += "-r " + std::to_string(hot) + " ";
      cmd += FLAGS_tmp_snapshot + " > /dev/null 2>&1";

      auto tr0 = Clock::now();
      int rc = std::system(cmd.c_str());
      auto tr1 = Clock::now();
      double ligra_run_s = SecondsSince(tr0, tr1);

      if (rc != 0) {
        std::cerr << "[warn] external Ligra returned non-zero rc=" << rc
                  << " (cmd=" << cmd << ")\n";
      }

      std::cout << "[ligra_external] i=" << i << " t=" << t
                << " tree_export_s=" << tree_export_s << " write_s=" << write_s
                << " ligra_run_s=" << ligra_run_s
                << " total_s=" << (tree_export_s + write_s + ligra_run_s)
                << "\n";
    }
  }

  std::cout << "[interval_graph_bfs]\n";
  std::cout << "n=" << n << " m=" << m << " tmax=" << tmax
            << " max_len=" << max_len << " seed=" << FLAGS_seed << "\n";
  std::cout << "hot_vertex=" << hot << " hot_frac=" << FLAGS_hot_frac
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " pred=" << FLAGS_pred << "\n";
  std::cout << "build_graph_s=" << build_s << "\n";
  std::cout << "q=" << q << "\n";

  // In-memory snapshot baselines
  std::cout << "avg_tree_export_csr_s=" << (sum_tree_export_s / q) << "\n";
  std::cout << "static_bfs_on_csr_s=" << (sum_tree_static_s / q) << "\n";
  std::cout << "avg_tree_total_export_plus_static_s=" << (sum_tree_total_s / q)
            << "\n";

  if (do_brute_snapshot) {
    std::cout << "avg_bruteforce_export_csr_s=" << (sum_brute_export_s / q)
              << "\n";
    std::cout << "avg_bruteforce_static_bfs_on_csr_s="
              << (sum_brute_static_s / q) << "\n";
    std::cout << "avg_bruteforce_total_export_plus_static_s="
              << (sum_brute_total_s / q) << "\n";
  }

  // Online baselines
  std::cout << "online_interval_bfs_s=" << (sum_online_tree_s / q) << "\n";
  if (do_online_hybrid) {
    std::cout << "online_hybrid_degree_threshold=" << hybrid_thr << "\n";
    std::cout << "online_hybrid_bfs_s=" << (sum_online_hybrid_s / q) << "\n";
  }
  if (do_online_brute) {
    std::cout << "online_bruteforce_bfs_s=" << (sum_online_brute_s / q) << "\n";
  }

  // Sanity
  std::cout << "sanity_last_reach_tree_static=" << last_reach_tree_static
            << " sanity_last_reach_online_interval=" << last_reach_online_tree
            << "\n";
  if (do_brute_snapshot) {
    std::cout << "sanity_last_reach_bruteforce_static="
              << last_reach_brute_static << "\n";
  }
  if (do_online_hybrid) {
    std::cout << "sanity_last_reach_online_hybrid=" << last_reach_online_hybrid
              << "\n";
  }
  if (do_online_brute) {
    std::cout << "sanity_last_reach_online_bruteforce="
              << last_reach_online_brute << "\n";
  }

  if (!FLAGS_ligra_bfs_bin.empty()) {
    std::cout << "[note] external Ligra timings printed per-query above "
                 "(include parse).\n";
  }

  return 0;
}

/*
OMP_NUM_THREADS=8 \
MKL_NUM_THREADS=8 \
OPENBLAS_NUM_THREADS=8 \
NUMEXPR_NUM_THREADS=8 \
PARLAY_NUM_THREADS=8 \
./interval_graph_bfs

OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8
PARLAY_NUM_THREADS=8 \./interval_graph_bfs -q 100 -n=200000 --max_len=200000
*/
