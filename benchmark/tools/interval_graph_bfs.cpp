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
#include <tuple>
#include <utility>
#include <vector>

#include "gflags/gflags.h"
#include "io.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "temporal_interval_graph.h"

using Clock = std::chrono::steady_clock;

// -------------------- synthetic knobs --------------------
DEFINE_uint32(n, 200000, "number of vertices (synthetic mode)");
DEFINE_uint64(m, 10000000, "number of directed edges (synthetic mode)");
DEFINE_uint32(tmax, 200000, "time domain is [0, tmax-1] (synthetic mode)");
DEFINE_uint32(max_len, 10000, "maximum interval length (synthetic mode)");
DEFINE_uint32(seed, 1, "random seed");

DEFINE_uint32(hot_vertex, 0,
              "hot vertex id (also BFS source) (synthetic mode)");
DEFINE_double(hot_frac, 0.3,
              "fraction of edges whose source is hot_vertex during generation");
DEFINE_bool(bidirectional, true,
            "if true, insert reverse edges too (synthetic mode)");

// -------------------- common knobs --------------------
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
DEFINE_string(ligra_bfs_bin, "",
              "path to Ligra BFS binary (optional). If set, we will write a "
              "snapshot in PBBS AdjacencyGraph format and invoke this binary");
DEFINE_string(tmp_snapshot, "/dev/shm/snapshot.adj",
              "where to write the temporary PBBS snapshot for external Ligra");

// --------------------  dataset mode --------------------
// If set (non-empty), we read project_root/dataset/<dataset_bin> and IGNORE
// synthetic generation. Graph will be built as BIDIRECTIONAL (forced).
DEFINE_string(
    dataset_bin, "",
    "if non-empty, load dataset from dataset/<dataset_bin> using io.h");
DEFINE_string(dataset_dir, "../../dataset",
              "dataset directory (relative to benchmark/ run dir by default)");
DEFINE_bool(dataset_shuffle_ts, false,
            "pass shuffle=true into io.h reader (usually keep false)");
DEFINE_int64(dataset_max_updates, -1,
             "max updates to read from .bin (-1 means all)");
DEFINE_uint32(dataset_tmax_override, 0,
              "if >0, override inferred tmax (time domain is [0, tmax-1])");

namespace {

double SecondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
}

template <class CSR>
void WritePbbsAdjacencyGraph(const std::string& path, const CSR& csr) {
  std::ofstream out(path);
  if (!out) throw std::runtime_error("failed to open " + path);
  out << "AdjacencyGraph\n";
  out << csr.n << " " << csr.m() << "\n";
  for (uintV u = 0; u < csr.n; u++) {
    out << csr.offsets[u] << (u + 1 == csr.n ? "\n" : " ");
  }
  for (size_t i = 0; i < csr.m(); i++) {
    out << csr.edges[i] << (i + 1 == csr.m() ? "\n" : " ");
  }
}

// ------------------------------------------------------------
// Fair BFS core: all BFS variants share the same frontier build.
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

// Static BFS on CSR snapshot (outgoing adjacency).
template <class CSR>
size_t StaticBFS(uintV source, const CSR& csr) {
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    size_t l = csr.offsets[u];
    size_t r = csr.offsets[u + 1];
    for (size_t i = l; i < r; i++) emit(csr.edges[i]);
  };
  return BFSCore(source, csr.n, enum_neighbors);
}

// Online BFS via interval-tree stabbing (neighbors at time t).
template <typename Info, typename Pred>
size_t OnlineBFSInterval(uintV source, const TemporalIntervalGraph<Info>& G,
                         uintT t, Pred pred) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    G.GetNeighborsAt(u, t, pred, [&](const Edge& e) { emit(e.v); });
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

// Online BFS via brute-force scan of adjacency lists (neighbors at time t).
template <typename Info, typename Pred>
size_t OnlineBFSBruteforce(uintV source, const TemporalIntervalGraph<Info>& G,
                           uintT t, Pred pred) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    G.GetNeighborsAtBruteforce(u, t, pred, [&](const Edge& e) { emit(e.v); });
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

// Online BFS via hybrid neighbor query.
template <typename Info, typename Pred>
size_t OnlineBFSHybrid(uintV source, const TemporalIntervalGraph<Info>& G,
                       uintT t, Pred pred, size_t degree_threshold) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;
  auto enum_neighbors = [&](uintV u, auto&& emit) {
    G.GetNeighborsAtHybrid(
        u, t, pred, [&](const Edge& e) { emit(e.v); }, degree_threshold);
  };
  return BFSCore(source, G.num_vertices(), enum_neighbors);
}

// ------------------------------------------------------------
// Dataset loader: read .bin updates via IO::get_unweighted_graph_edges and
// convert to interval edges [st, ed] (inclusive).
//
// Semantics used here:
//   - INSERT at time ts: edge becomes active starting at ts
//   - DELETE at time ts: edge becomes inactive at ts (so last active time is
//   ts-1)
//   - If an INSERT has no following DELETE, we close at end_time (tmax-1)
//
// Also returns a query time range [qlo, qhi] computed from the MIN/MAX
// timestamps that appear in the update stream, then clamped by tmax_override.
//
// NOTE: io.h's get_unweighted_graph_edges() canonicalizes (src,dst) to
// (min,max). You said you'll build a bidirectional graph anyway, so it's OK for
// now.
// ------------------------------------------------------------
template <typename Info>
static std::tuple<uintV, uintT, uintT, uintT,
                  parlay::sequence<typename TemporalIntervalGraph<Info>::Edge>>
LoadIntervalEdgesFromBin(const std::string& filename, bool shuffle,
                         int64_t max_updates_to_read, uint32_t tmax_override) {
  using Edge = typename TemporalIntervalGraph<Info>::Edge;

  // Read updates: (u, v, op, ts)
  auto [updates, n_nodes] = IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
      filename, shuffle, max_updates_to_read);
  if (updates.empty()) {
    throw std::runtime_error("dataset has 0 updates: " + filename);
  }

  // Sort by (u, v, ts)
  parlay::integer_sort_inplace(
      updates, [&](auto const& t) { return (uint64_t)std::get<3>(t); });
  parlay::sort_inplace(updates, [](auto const& a, auto const& b) {
    uint32_t au = (uint32_t)std::get<0>(a), av = (uint32_t)std::get<1>(a);
    uint32_t bu = (uint32_t)std::get<0>(b), bv = (uint32_t)std::get<1>(b);
    uint32_t at = (uint32_t)std::get<3>(a), bt = (uint32_t)std::get<3>(b);
    if (au != bu) return au < bu;
    if (av != bv) return av < bv;
    return at < bt;
  });

  const uint32_t min_ts_raw = (uint32_t)std::get<3>(updates.front());
  const uint32_t max_ts_raw = (uint32_t)std::get<3>(updates.back());

  const uintT inferred_tmax =
      (tmax_override > 0) ? (uintT)tmax_override : (uintT)(max_ts_raw + 1);

  // Query time range should be within [0, inferred_tmax-1].
  uintT qlo = 0, qhi = 0;
  if (inferred_tmax == 0) {
    qlo = qhi = 0;
  } else {
    const uint32_t hi_cap = (uint32_t)inferred_tmax - 1;
    qlo = (uintT)std::min<uint32_t>(min_ts_raw, hi_cap);
    qhi = (uintT)std::min<uint32_t>(max_ts_raw, hi_cap);
    if (qlo > qhi) qlo = qhi;  // safety
  }

  parlay::sequence<Edge> out;
  out.reserve(updates.size() / 2 + 1);

  auto push_interval = [&](uint32_t u, uint32_t v, uint32_t st, uint32_t ed,
                           Info info) {
    if (st > ed) return;
    if (inferred_tmax == 0) return;
    // clamp into [0, inferred_tmax-1]
    if (st >= (uint32_t)inferred_tmax) return;
    if (ed >= (uint32_t)inferred_tmax) ed = (uint32_t)inferred_tmax - 1;
    out.push_back(Edge{(uintV)u, (uintV)v, (uintT)st, (uintT)ed, info});
  };

  // Per-edge state machine
  uint32_t cur_u = (uint32_t)std::get<0>(updates[0]);
  uint32_t cur_v = (uint32_t)std::get<1>(updates[0]);
  bool active = false;
  uint32_t cur_st = 0;
  Info info_ctr = 0;

  auto flush_edge = [&]() {
    if (active) {
      push_interval(cur_u, cur_v, cur_st, (uint32_t)inferred_tmax - 1,
                    info_ctr++);
      active = false;
    }
  };

  for (size_t i = 0; i < updates.size(); i++) {
    uint32_t u = (uint32_t)std::get<0>(updates[i]);
    uint32_t v = (uint32_t)std::get<1>(updates[i]);
    IO::UpdateInfo op = (IO::UpdateInfo)std::get<2>(updates[i]);
    uint32_t ts = (uint32_t)std::get<3>(updates[i]);

    if (u != cur_u || v != cur_v) {
      flush_edge();
      cur_u = u;
      cur_v = v;
      active = false;
    }

    if (op == IO::UpdateInfo::INSERT) {
      if (!active) {
        active = true;
        cur_st = ts;
      } else {
        // duplicate INSERT while active -> ignore
      }
    } else {  // DELETE
      if (active) {
        uint32_t ed = (ts == 0) ? 0u : (ts - 1);
        push_interval(cur_u, cur_v, cur_st, ed, info_ctr++);
        active = false;
      } else {
        // DELETE while inactive -> ignore
      }
    }
  }
  flush_edge();

  return {(uintV)n_nodes, inferred_tmax, qlo, qhi, out};
}

static uintV ArgMaxOutDegree(const parlay::sequence<size_t>& deg) {
  if (deg.empty()) return 0;
  size_t best_d = deg[0];
  uintV best_u = 0;
  for (uintV u = 1; u < (uintV)deg.size(); u++) {
    if (deg[u] > best_d) {
      best_d = deg[u];
      best_u = u;
    }
  }
  return best_u;
}

}  // namespace

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  using Info = uint32_t;
  using Edge = TemporalIntervalGraph<Info>::Edge;

  // -------------------- build graph (dataset or synthetic)
  // --------------------
  uintV n = 0;
  uintT tmax = 0;
  uint64_t m = 0;

  uintV source = 0;  // BFS source (hot / max-degree)
  double build_s = 0.0;

  TemporalIntervalGraph<Info> G(0);

  // Query time range (dataset mode will override these)
  uintT query_lo = 0;
  uintT query_hi = 0;

  if (!FLAGS_dataset_bin.empty()) {
    std::string path = FLAGS_dataset_bin;
    if (path.find('/') == std::string::npos) {
      path = FLAGS_dataset_dir + "/" + path;
    }

    auto t0 = Clock::now();
    auto [n_file, tmax_file, qlo_file, qhi_file, iv_edges] =
        LoadIntervalEdgesFromBin<Info>(path, FLAGS_dataset_shuffle_ts,
                                       FLAGS_dataset_max_updates,
                                       FLAGS_dataset_tmax_override);
    // Build interval trees (this can be significant; keep it in build_graph_s)
    G = TemporalIntervalGraph<Info>(n_file, iv_edges, /*bidirectional=*/true);
    // Pick BFS source as max out-degree vertex in the *base* graph.
    parlay::sequence<size_t> deg(n_file);
    for (uintV u = 0; u < n_file; u++) deg[u] = G.out_degree_all(u);
    source = ArgMaxOutDegree(deg);

    auto t1 = Clock::now();

    n = n_file;
    tmax = tmax_file;
    query_lo = qlo_file;
    query_hi = qhi_file;

    m = (uint64_t)G.num_edges();
    build_s = SecondsSince(t0, t1);

    std::cout << "[dataset_mode] file=" << path << " n=" << n
              << " inferred_tmax=" << tmax << " query_range=[" << query_lo
              << "," << query_hi << "]"
              << " edges(intervals)=" << (uint64_t)iv_edges.size()
              << " graph_m=" << m << " source=maxdeg=" << source
              << " outdeg=" << G.out_degree_all(source)
              << " bidirectional=true\n";
  } else {
    // synthetic (original behavior) -- DO NOT CHANGE
    if (FLAGS_n == 0) {
      std::cerr << "--n must be > 0\n";
      return 1;
    }
    if (FLAGS_tmax == 0) {
      std::cerr << "--tmax must be > 0\n";
      return 1;
    }

    n = (uintV)FLAGS_n;
    m = (uint64_t)FLAGS_m;
    tmax = (uintT)FLAGS_tmax;
    const uintT max_len = (uintT)FLAGS_max_len;

    const uintV hot =
        (uintV)std::min<uint32_t>(FLAGS_hot_vertex, (uint32_t)(n - 1));
    source = hot;

    std::mt19937 rng(FLAGS_seed);
    std::uniform_int_distribution<uintV> dist_v(0, n - 1);
    std::uniform_int_distribution<uintT> dist_t(0, tmax - 1);
    std::uniform_int_distribution<uintT> dist_len(0, max_len);
    std::uniform_real_distribution<double> dist_u01(0.0, 1.0);

    parlay::sequence<Edge> edges;
    edges.reserve((size_t)m);

    auto t_build0 = Clock::now();
    for (uint64_t i = 0; i < m; i++) {
      uintV u = (dist_u01(rng) < FLAGS_hot_frac) ? hot : dist_v(rng);
      uintV v = dist_v(rng);
      uintT st = dist_t(rng);
      uintT ed = st + dist_len(rng);
      if (ed >= tmax) ed = tmax - 1;
      edges.push_back(Edge{u, v, st, ed, (Info)i});
    }

    G = TemporalIntervalGraph<Info>(n, edges,
                                    /*bidirectional=*/FLAGS_bidirectional);
    auto t_build1 = Clock::now();
    build_s = SecondsSince(t_build0, t_build1);

    // (synthetic keeps the old query domain; unchanged)
    query_lo = 0;
    query_hi = (tmax == 0) ? 0 : (tmax - 1);
  }

  // -------------------- predicate --------------------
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

  // -------------------- query times --------------------
  const uint64_t q = (FLAGS_q == 0 ? 50 : FLAGS_q);

  std::mt19937 rng_q(FLAGS_seed ^ 0x9e3779b9u);

  // IMPORTANT: dataset mode queries must be sampled from [min_ts, max_ts] that
  // appear in the update stream (clamped by tmax_override). Synthetic remains
  // unchanged.
  std::uniform_int_distribution<uintT> dist_tq(query_lo, query_hi);

  std::vector<uintT> ts(q);
  for (uint64_t i = 0; i < q; i++) ts[i] = dist_tq(rng_q);

  // -------------------- switches --------------------
  const bool do_brute_snapshot = FLAGS_run_bruteforce_snapshot;
  const bool do_online_brute = FLAGS_run_online_bruteforce;
  const bool do_online_hybrid = FLAGS_hybrid_degree_threshold >= 0;
  const size_t hybrid_thr =
      do_online_hybrid ? (size_t)FLAGS_hybrid_degree_threshold : 0;

  // -------------------- run benchmarks --------------------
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
    auto csr_tree = G.ExportCSRAtOnePass(t, pred_fun);
    auto t1 = Clock::now();
    double tree_export_s = SecondsSince(t0, t1);

    // (2) static BFS on CSR (in-memory) -- fair BFS core
    auto t2 = Clock::now();
    size_t reach_tree = StaticBFS(source, csr_tree);
    auto t3 = Clock::now();
    double tree_static_s = SecondsSince(t2, t3);

    // (3) online BFS via interval-tree neighbor queries -- same BFS core
    auto t4 = Clock::now();
    size_t reach_online_tree = OnlineBFSInterval(source, G, t, pred_fun);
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
      size_t reach_brute = StaticBFS(source, csr_brute);
      auto b3 = Clock::now();
      double brute_static_s = SecondsSince(b2, b3);

      sum_brute_export_s += brute_export_s;
      sum_brute_static_s += brute_static_s;
      sum_brute_total_s += (brute_export_s + brute_static_s);
      last_reach_brute_static = reach_brute;
    }

    // (5) online hybrid BFS baseline
    if (do_online_hybrid) {
      auto h0 = Clock::now();
      size_t reach_h = OnlineBFSHybrid(source, G, t, pred_fun, hybrid_thr);
      auto h1 = Clock::now();
      double online_hybrid_s = SecondsSince(h0, h1);
      sum_online_hybrid_s += online_hybrid_s;
      last_reach_online_hybrid = reach_h;
    }

    // (6) optional online brute-force BFS
    if (do_online_brute) {
      auto ob0 = Clock::now();
      size_t reach_ob = OnlineBFSBruteforce(source, G, t, pred_fun);
      auto ob1 = Clock::now();
      double online_brute_s = SecondsSince(ob0, ob1);
      sum_online_brute_s += online_brute_s;
      last_reach_online_brute = reach_ob;
    }

    // Optional external Ligra invocation (only when you pass --ligra_bfs_bin).
    if (!FLAGS_ligra_bfs_bin.empty()) {
      auto tw0 = Clock::now();
      WritePbbsAdjacencyGraph(FLAGS_tmp_snapshot, csr_tree);
      auto tw1 = Clock::now();
      double write_s = SecondsSince(tw0, tw1);

      std::string cmd = "\"" + FLAGS_ligra_bfs_bin + "\" ";
      // dataset mode is always bidirectional; synthetic depends on flag
      if (FLAGS_dataset_bin.empty() ? FLAGS_bidirectional : true) cmd += "-s ";
      cmd += "-r " + std::to_string(source) + " ";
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

  // -------------------- report --------------------
  std::cout << "[interval_graph_bfs]\n";
  std::cout << "mode=" << (FLAGS_dataset_bin.empty() ? "synthetic" : "dataset")
            << "\n";
  std::cout << "n=" << n << " m=" << m << " tmax=" << tmax
            << " seed=" << FLAGS_seed << "\n";
  if (FLAGS_dataset_bin.empty()) {
    std::cout << "hot_vertex=" << source << " hot_frac=" << FLAGS_hot_frac
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " pred=" << FLAGS_pred << "\n";
    std::cout << "max_len=" << (uintT)FLAGS_max_len << "\n";
  } else {
    std::cout << "dataset_bin=" << FLAGS_dataset_bin
              << " dataset_dir=" << FLAGS_dataset_dir << " bidirectional=true"
              << " pred=" << FLAGS_pred << "\n";
    std::cout << "source=maxdeg_vertex=" << source
              << " outdeg=" << G.out_degree_all(source) << "\n";
    std::cout << "dataset_query_range=[" << query_lo << "," << query_hi
              << "]\n";
  }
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
# synthetic (original)
OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8
\ PARLAY_NUM_THREADS=8 ./interval_graph_bfs -q 100 -n=200000 --max_len=200000

# dataset mode: reads ../dataset/antarctica.bin (relative to benchmark/)
OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8
\ PARLAY_NUM_THREADS=8 ./interval_graph_bfs --dataset_bin=antarctica.bin -q 50

# if you want explicit tmax
./interval_graph_bfs --dataset_bin=antarctica.bin --dataset_tmax_override=500000
-q 50
*/

/*
OMP_NUM_THREADS=8 \
MKL_NUM_THREADS=8 \
OPENBLAS_NUM_THREADS=8 \
NUMEXPR_NUM_THREADS=8 \
PARLAY_NUM_THREADS=8 \
./interval_graph_bfs

OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8
\ PARLAY_NUM_THREADS=8 ./interval_graph_bfs -q 100 -n=200000 --max_len=200000
*/
