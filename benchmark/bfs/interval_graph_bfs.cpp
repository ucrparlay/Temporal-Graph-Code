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
#include <sstream>
#include <limits>
#include <vector>
#include "parlay/parallel.h" 

#include "gflags/gflags.h"
#include "io.h"
#include "bfs_core.h"
#include "bfs.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

#include "temporal_graph.h"
#include "interval_tree.h"  // IntervalTreeContainer<Weight>
#include <limits>

static constexpr uintV kNoVertex = std::numeric_limits<uintV>::max();

using Clock = std::chrono::steady_clock;
using namespace std;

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
DEFINE_bool(run_online_hybrid_flattened, true,
            "also run ONLINE hybrid BFS using materialize+flatten style BFS");
DEFINE_bool(run_static_serial, false,
            "also run serial static BFS on extracted CSR snapshot");

// -------------------- common knobs --------------------
DEFINE_uint64(q, 50, "number of query time points");
DEFINE_string(pred, "none", "predicate: none | even_v | even_w | v_lt_half");
// Baselines
DEFINE_bool(run_bruteforce_snapshot, false,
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

DEFINE_string(
    dataset_tsv, "",
    "if non-empty, load interval edges from TSV: each line u v st ed. "
    "If set, this takes priority over --dataset_bin.");

DEFINE_uint32(dataset_n_override, 0,
              "if >0, override inferred n when reading --dataset_tsv");

namespace {

double SecondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
}
static void PrintProgress(uint64_t done, uint64_t total,
                          Clock::time_point t0,
                          const char* tag = "q") {
  if (total == 0) return;

  double elapsed = SecondsSince(t0, Clock::now());
  double avg = (done > 0) ? (elapsed / (double)done) : 0.0;
  double eta = avg * (double)(total - done);

  // progress bar
  const int bar_w = 30;
  double frac = (double)done / (double)total;
  int fill = (int)(frac * bar_w + 0.5);

  std::ostringstream oss;
  oss << "\r[" << tag << "] "
      << done << "/" << total << " "
      << (int)(frac * 100.0) << "% "
      << "|";
  for (int i = 0; i < bar_w; i++) oss << (i < fill ? "#" : "-");
  oss << "| "
      << "avg=" << avg << "s "
      << "eta=" << eta << "s   ";

  std::cerr << oss.str() << std::flush;

  if (done == total) std::cerr << "\n";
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


// Static BFS on CSR snapshot (outgoing adjacency).
//template <class CSR>
//size_t StaticBFS(uintV source, const CSR& csr) {
//  auto count_neighbors = [&](uintV u) -> size_t {
//    return (size_t)(csr.offsets[u + 1] - csr.offsets[u]);
//  };

 // auto fill_neighbors = [&](uintV u, uintV* out) {
 //   size_t l = (size_t)csr.offsets[u];
 //   size_t r = (size_t)csr.offsets[u + 1];
 //   for (size_t i = l; i < r; i++) *out++ = csr.edges[i];
 // };

  //return BFSCore_Flattened(source, csr.n, count_neighbors, fill_neighbors);
//}

template <class CSR>
size_t StaticBFS(uintV source, const CSR& csr) {
  uintV n = csr.n;
  auto visited = parlay::tabulate<std::atomic<bool>>(
      n, [source](long i) { return i == (long)source; });

  parlay::sequence<uintV> frontier(1, source);
  size_t visited_cnt = 1;

  while (!frontier.empty()) {
    auto next_candidates = parlay::flatten(
        parlay::map(frontier, [&](uintV u) {
          size_t deg = static_cast<size_t>(csr.offsets[u + 1] - csr.offsets[u]);
          const uintV* nbrs = csr.edges.begin() + static_cast<size_t>(csr.offsets[u]);

          return parlay::tabulate<uintV>(deg, [&](size_t i) -> uintV {
            uintV v = nbrs[i];
            bool expected = false;
            if (!visited[v].load(std::memory_order_relaxed) &&
                visited[v].compare_exchange_strong(
                    expected, true, std::memory_order_relaxed)) {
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


template <class CSR>
size_t StaticBFS_Serial(uintV source, const CSR& csr) {
  const uintV n = csr.n;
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
      const size_t l = static_cast<size_t>(csr.offsets[u]);
      const size_t r = static_cast<size_t>(csr.offsets[u + 1]);

      for (size_t i = l; i < r; ++i) {
        const uintV v = csr.edges[i];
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




// ------------------------------------------------------------
// Dataset loader: read .bin updates and convert to interval edges [st, ed].
// Edge = TemporalEdge<Weight, TimeInterval>, store "Info" in weight (e.w).
// ------------------------------------------------------------
template <typename Weight>
static std::tuple<uintV, uintT, uintT, uintT,
                  parlay::sequence<TemporalEdge<Weight, TimeInterval>>>
LoadIntervalEdgesFromBin_TemporalGraph(const std::string& filename, bool shuffle,
                                       int64_t max_updates_to_read,
                                       uint32_t tmax_override) {
  using Edge = TemporalEdge<Weight, TimeInterval>;

  auto [updates, n_nodes] = IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
      filename, shuffle, max_updates_to_read);
  if (updates.empty()) {
    throw std::runtime_error("dataset has 0 updates: " + filename);
  }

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

  uintT qlo = 0, qhi = 0;
  if (inferred_tmax == 0) {
    qlo = qhi = 0;
  } else {
    const uint32_t hi_cap = (uint32_t)inferred_tmax - 1;
    qlo = (uintT)std::min<uint32_t>(min_ts_raw, hi_cap);
    qhi = (uintT)std::min<uint32_t>(max_ts_raw, hi_cap);
    if (qlo > qhi) qlo = qhi;
  }

  parlay::sequence<Edge> out;
  out.reserve(updates.size() / 2 + 1);

  Weight w_ctr = 0;

  auto push_interval = [&](uint32_t u, uint32_t v, uint32_t st, uint32_t ed,
                           Weight w) {
    if (st > ed) return;
    if (inferred_tmax == 0) return;
    if (st >= (uint32_t)inferred_tmax) return;
    if (ed >= (uint32_t)inferred_tmax) ed = (uint32_t)inferred_tmax - 1;
    out.push_back(Edge{(uintV)u, (uintV)v, w, {(uintT)st, (uintT)ed}});
  };

  uint32_t cur_u = (uint32_t)std::get<0>(updates[0]);
  uint32_t cur_v = (uint32_t)std::get<1>(updates[0]);
  bool active = false;
  uint32_t cur_st = 0;

  auto flush_edge = [&]() {
    if (active) {
      push_interval(cur_u, cur_v, cur_st, (uint32_t)inferred_tmax - 1, w_ctr++);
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
      }
    } else {  // DELETE
      if (active) {
        uint32_t ed = (ts == 0) ? 0u : (ts - 1);
        push_interval(cur_u, cur_v, cur_st, ed, w_ctr++);
        active = false;
      }
    }
  }
  flush_edge();

  return {(uintV)n_nodes, inferred_tmax, qlo, qhi, out};
}


template <typename Weight>
static std::tuple<uintV, uintT, uintT, uintT,
                  parlay::sequence<TemporalEdge<Weight, TimeInterval>>>
LoadIntervalEdgesFromTSV_TemporalGraph(const std::string& filename,
                                       uint32_t n_override,
                                       uint32_t tmax_override) {
  using Edge = TemporalEdge<Weight, TimeInterval>;

  std::ifstream in(filename);
  if (!in) throw std::runtime_error("failed to open tsv: " + filename);

  parlay::sequence<Edge> out;
  out.reserve(1 << 20);  // arbitrary; grows as needed

  uint64_t line_no = 0;
  uint64_t w_ctr = 0;

  uint32_t max_vid = 0;
  uint32_t min_st = std::numeric_limits<uint32_t>::max();
  uint32_t max_ed = 0;

  auto is_digit = [](char c) { return c >= '0' && c <= '9'; };

  std::string line;
  while (std::getline(in, line)) {
    line_no++;
    if (line.empty()) continue;
    // skip comments
    if (line[0] == '#') continue;

    // allow comma-separated too
    for (char& c : line) {
      if (c == ',') c = ' ';
    }

    // skip header-like lines (first non-space not digit)
    size_t p = 0;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) p++;
    if (p == line.size()) continue;
    if (!is_digit(line[p])) continue;

    uint32_t u, v, st, ed;
    // parse 4 ints from the line
    {
      std::istringstream iss(line);
      if (!(iss >> u >> v >> st >> ed)) {
        throw std::runtime_error("bad line in tsv at line " +
                                 std::to_string(line_no) + ": " + line);
      }
    }

    if (st > ed) continue;  // skip invalid interval

    max_vid = std::max(max_vid, std::max(u, v));
    min_st = std::min(min_st, st);
    max_ed = std::max(max_ed, ed);

    out.push_back(Edge{(uintV)u, (uintV)v, (Weight)w_ctr++, {(uintT)st, (uintT)ed}});
  }

  if (out.empty()) {
    throw std::runtime_error("tsv has 0 edges: " + filename);
  }

  uint32_t inferred_n = (n_override > 0) ? n_override : (max_vid + 1u);
  uint32_t inferred_tmax =
      (tmax_override > 0) ? tmax_override : (max_ed + 1u);

  if (inferred_n == 0) inferred_n = 1;
  if (inferred_tmax == 0) inferred_tmax = 1;

  // clamp intervals to [0, tmax-1] to be safe
  const uint32_t hi_cap = inferred_tmax - 1u;
  for (size_t i = 0; i < out.size(); i++) {
    auto& e = out[i];
    uint32_t st = (uint32_t)e.temporal_info.first;
    uint32_t ed = (uint32_t)e.temporal_info.second;
    if (st > hi_cap) {
      // completely out of range; drop by making empty (we'll filter later)
      e.temporal_info = {(uintT)1, (uintT)0};
      continue;
    }
    if (ed > hi_cap) ed = hi_cap;
    e.temporal_info = {(uintT)st, (uintT)ed};
  }
  // filter dropped
  out = parlay::filter(out, [](const Edge& e) {
    return e.temporal_info.first <= e.temporal_info.second;
  });

  if (out.empty()) {
    throw std::runtime_error("after clamping, tsv has 0 valid edges: " + filename);
  }

  // query range
  uintT qlo = 0, qhi = 0;
  {
    uint32_t lo = (min_st == std::numeric_limits<uint32_t>::max()) ? 0u : min_st;
    uint32_t hi = max_ed;
    qlo = (uintT)std::min<uint32_t>(lo, hi_cap);
    qhi = (uintT)std::min<uint32_t>(hi, hi_cap);
    if (qlo > qhi) qlo = qhi;
  }

  return {(uintV)inferred_n, (uintT)inferred_tmax, qlo, qhi, out};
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

template <typename Edge>
parlay::sequence<Edge> MakeBidirectional(const parlay::sequence<Edge>& edges) {
  parlay::sequence<Edge> out = edges;
  size_t m0 = edges.size();
  out.resize(2 * m0);
  parlay::parallel_for(0, m0, [&](size_t i) {
    const auto& e = edges[i];
    out[m0 + i] = Edge{e.v, e.u, e.w, e.temporal_info};
  });
  return out;
}

enum class PredKind { None, EvenV, EvenW, VLtHalf };

PredKind ParsePredKind(const std::string& s) {
  if (s == "none") return PredKind::None;
  if (s == "even_v") return PredKind::EvenV;
  if (s == "even_w") return PredKind::EvenW;
  if (s == "v_lt_half") return PredKind::VLtHalf;
  return PredKind::None;
}

template <typename Graph, typename Edge, typename PredFn>
void RunBenchWithPred(const Graph& G, uintV n, uintT tmax, uint64_t m, uintV source,
                      double build_s, uintT query_lo, uintT query_hi,
                      const std::vector<uintT>& ts, PredFn pred_fun) {
  const uint64_t q = (uint64_t)ts.size();
  

  const bool do_brute_snapshot = FLAGS_run_bruteforce_snapshot;
  const bool do_online_brute = FLAGS_run_online_bruteforce;
  const bool do_online_hybrid = FLAGS_hybrid_degree_threshold >= 0;
  const bool do_static_serial = FLAGS_run_static_serial;
  const size_t hybrid_thr =
      do_online_hybrid ? (size_t)FLAGS_hybrid_degree_threshold : 0;
  const bool do_online_hybrid_flattened = (FLAGS_hybrid_degree_threshold >= 0) && FLAGS_run_online_hybrid_flattened;

  double sum_online_hybrid_flattened_s = 0.0;
  size_t last_reach_online_hybrid_flattened = 0;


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

  double sum_tree_static_serial_s = 0.0;
  double sum_brute_static_serial_s = 0.0;

  size_t last_reach_tree_static_serial = 0;
  size_t last_reach_brute_static_serial = 0;

auto bench_t0 = Clock::now();
  for (uint64_t i = 0; i < q; i++) {
    uintT t =1300000000;// ts[i];

    auto t0 = Clock::now();

    using Predicate = typename Graph::Predicate;
    std::vector<Predicate> preds;
    preds.reserve(2);
    preds.push_back(Predicate::Cover(t));
    preds.push_back(Predicate::Custom([&](const Edge& e){ return pred_fun(e); }));
    auto csr_tree = G.extract_graph(preds);

    auto t1 = Clock::now();
    double tree_export_s = SecondsSince(t0, t1);

    auto t2 = Clock::now();
    size_t reach_tree = StaticBFS(source, csr_tree);
    auto t3 = Clock::now();
    double tree_static_s = SecondsSince(t2, t3);

    double tree_static_serial_s = 0.0;
    size_t reach_tree_serial = 0;
    if (do_static_serial) {
      auto ts0 = Clock::now();
      reach_tree_serial = StaticBFS_Serial(source, csr_tree);
      auto ts1 = Clock::now();
      tree_static_serial_s = SecondsSince(ts0, ts1);
      sum_tree_static_serial_s += tree_static_serial_s;
      last_reach_tree_static_serial = reach_tree_serial;
      cout<<"serial: "<<i<<" "<<tree_static_serial_s<<" "<<reach_tree_serial<<endl;
    }

    auto t4 = Clock::now();
    size_t reach_online_tree = OnlineBFS_Tree(source, G, t, pred_fun);
    auto t5 = Clock::now();
    double online_tree_s = SecondsSince(t4, t5);

    sum_tree_export_s += tree_export_s;
    sum_tree_static_s += tree_static_s;
    sum_tree_total_s += (tree_export_s + tree_static_s);
    sum_online_tree_s += online_tree_s;

    last_reach_tree_static = reach_tree;
    last_reach_online_tree = reach_online_tree;
    cout<<source<<endl;
    auto b0 = Clock::now();
    auto csr_brute = G.extract_graph_bruteforce(t,pred_fun);
    auto b1 = Clock::now();
    if (do_brute_snapshot) {
      
      //auto csr_brute = G.extract_graph_bruteforce(t,pred_fun);
      
      double brute_export_s = SecondsSince(b0, b1);

      auto b2 = Clock::now();
      size_t reach_brute = StaticBFS(source, csr_brute);
      auto b3 = Clock::now();
      double brute_static_s = SecondsSince(b2, b3);

      
      

      sum_brute_export_s += brute_export_s;
      sum_brute_static_s += brute_static_s;
      sum_brute_total_s += (brute_export_s + brute_static_s);
      last_reach_brute_static = reach_brute;
      cout<<"brute: "<<i<<" "<<brute_static_s<<" "<<reach_brute<<endl;
    }
    if (do_static_serial) {
      double brute_static_serial_s = 0.0;
      size_t reach_brute_serial = 0;
        auto bs0 = Clock::now();
        reach_brute_serial = StaticBFS_Serial(source, csr_brute);
        auto bs1 = Clock::now();
        brute_static_serial_s = SecondsSince(bs0, bs1);
        sum_brute_static_serial_s += brute_static_serial_s;
        last_reach_brute_static_serial = reach_brute_serial;
        cout<<"serial: "<<i<<" "<<brute_static_serial_s<<" "<<reach_brute_serial<<endl;
      }

    if (do_online_hybrid) {
      auto h0 = Clock::now();
      size_t reach_h = OnlineBFS_Hybrid(source, G, t, pred_fun, hybrid_thr);
      auto h1 = Clock::now();
      double online_hybrid_s = SecondsSince(h0, h1);
      sum_online_hybrid_s += online_hybrid_s;
      last_reach_online_hybrid = reach_h;
      cout<<"hybrid: "<<i<<" "<<online_hybrid_s<<" "<<reach_h<<endl;
    }

    if (do_online_brute) {
      auto ob0 = Clock::now();
      size_t reach_ob = OnlineBFS_Brute(source, G, t, pred_fun);
      auto ob1 = Clock::now();
      double online_brute_s = SecondsSince(ob0, ob1);
      sum_online_brute_s += online_brute_s;
      last_reach_online_brute = reach_ob;
      cout<<"onlinebrute: "<<i<<" "<<online_brute_s<<" "<<reach_ob<<endl;
    }
    if (do_online_hybrid_flattened) {
      auto hn0 = Clock::now();
      size_t reach_hn =
          OnlineBFS_Hybrid_Flattened(source, G, t, pred_fun, hybrid_thr);
      auto hn1 = Clock::now();
      double online_hybrid_flattened_s = SecondsSince(hn0, hn1);
      sum_online_hybrid_flattened_s += online_hybrid_flattened_s;
      last_reach_online_hybrid_flattened = reach_hn;
      cout<<"hybrid_flattened: "<<i<<" "<<online_hybrid_flattened_s<<" "<<reach_hn<<endl;
    }


    if (!FLAGS_ligra_bfs_bin.empty()) {
      auto tw0 = Clock::now();
      WritePbbsAdjacencyGraph(FLAGS_tmp_snapshot, csr_tree);
      auto tw1 = Clock::now();
      double write_s = SecondsSince(tw0, tw1);

      std::string cmd = "\"" + FLAGS_ligra_bfs_bin + "\" ";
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
    PrintProgress(i + 1, q, bench_t0, "q");
  }

  // -------------------- report --------------------
  std::cout << "[interval_graph_bfs]\n";
  std::cout << "mode="
            << ((!FLAGS_dataset_tsv.empty() || !FLAGS_dataset_bin.empty())
                    ? "dataset"
                    : "synthetic")
            << "\n";
  std::cout << "n=" << n << " m=" << m << " tmax=" << tmax
            << " seed=" << FLAGS_seed << "\n";
  if (FLAGS_dataset_bin.empty()) {
    std::cout << "hot_vertex=" << source << " hot_frac=" << FLAGS_hot_frac
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " pred=" << FLAGS_pred << "\n";
    std::cout << "max_len=" << (uintT)FLAGS_max_len << "\n";
  } else {
if (!FLAGS_dataset_tsv.empty()) {
      std::cout << "dataset_tsv=" << FLAGS_dataset_tsv;
    } else {
      std::cout << "dataset_bin=" << FLAGS_dataset_bin;
    }
    std::cout << " dataset_dir=" << FLAGS_dataset_dir
              << " bidirectional=true"
              << " pred=" << FLAGS_pred << "\n";
    std::cout << "source=maxdeg_vertex=" << source
              << " outdeg=" << G.get_edges_ref(source).size() << "\n";
    std::cout << "dataset_query_range=[" << query_lo << "," << query_hi
              << "]\n";
  }
  std::cout << "build_graph_s=" << build_s << "\n";
  std::cout << "q=" << q << "\n";

  std::cout << "avg_tree_export_csr_s=" << (sum_tree_export_s / q) << "\n";
  std::cout << "static_bfs_on_csr_s=" << (sum_tree_static_s / q) << "\n";
  std::cout << "avg_tree_total_export_plus_static_s=" << (sum_tree_total_s / q)
            << "\n";
  if (FLAGS_run_static_serial) {
    std::cout << "static_bfs_serial_on_csr_s="
              << (sum_tree_static_serial_s / q) << "\n";
  }

  if (FLAGS_run_bruteforce_snapshot) {
    std::cout << "avg_bruteforce_export_csr_s=" << (sum_brute_export_s / q)
              << "\n";
    std::cout << "avg_bruteforce_static_bfs_on_csr_s="
              << (sum_brute_static_s / q) << "\n";
    if (FLAGS_run_static_serial) {
      std::cout << "avg_bruteforce_static_bfs_serial_on_csr_s="
                << (sum_brute_static_serial_s / q) << "\n";
    }
    std::cout << "avg_bruteforce_total_export_plus_static_s="
              << (sum_brute_total_s / q) << "\n";
  }

  std::cout << "online_interval_bfs_s=" << (sum_online_tree_s / q) << "\n";
  if (FLAGS_hybrid_degree_threshold >= 0) {
    std::cout << "online_hybrid_degree_threshold=" << hybrid_thr << "\n";
    std::cout << "online_hybrid_bfs_s=" << (sum_online_hybrid_s / q) << "\n";
    if (FLAGS_run_online_hybrid_flattened) {
      std::cout << "online_hybrid_flattened_bfs_s="
                << (sum_online_hybrid_flattened_s / q) << "\n";
    }
  }

  if (FLAGS_run_online_bruteforce) {
    std::cout << "online_bruteforce_bfs_s=" << (sum_online_brute_s / q) << "\n";
  }

  std::cout << "sanity_last_reach_tree_static=" << last_reach_tree_static
            << " sanity_last_reach_online_interval=" << last_reach_online_tree
            << "\n";
  if (FLAGS_run_static_serial) {
    std::cout << "sanity_last_reach_tree_static_serial="
              << last_reach_tree_static_serial << "\n";
  }
  if (FLAGS_run_bruteforce_snapshot) {
    std::cout << "sanity_last_reach_bruteforce_static="
              << last_reach_brute_static << "\n";
    if (FLAGS_run_static_serial) {
      std::cout << "sanity_last_reach_bruteforce_static_serial="
                << last_reach_brute_static_serial << "\n";
    }

    }
  if (FLAGS_hybrid_degree_threshold >= 0) {
    std::cout << "sanity_last_reach_online_hybrid=" << last_reach_online_hybrid
              << "\n";
  }
    if (FLAGS_hybrid_degree_threshold >= 0 && FLAGS_run_online_hybrid_flattened) {
    std::cout << "sanity_last_reach_online_hybrid_flattened="
              << last_reach_online_hybrid_flattened << "\n";
  }

  if (FLAGS_run_online_bruteforce) {
    std::cout << "sanity_last_reach_online_bruteforce="
              << last_reach_online_brute << "\n";
  }

  if (!FLAGS_ligra_bfs_bin.empty()) {
    std::cout << "[note] external Ligra timings printed per-query above "
                 "(include parse).\n";
  }
}

}  // namespace

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);


  using Weight = uint32_t;
  using Graph = TemporalGraph<Weight, TimeInterval, IntervalTreeContainer<Weight>>;
  using Edge = typename Graph::Edge;

  uintV n = 0;
  uintT tmax = 0;
  uint64_t m = 0;

  uintV source = 0;
  double build_s = 0.0;

  Graph G(0);

  uintT query_lo = 0;
  uintT query_hi = 0;

  if (!FLAGS_dataset_tsv.empty()) {
    std::string path = FLAGS_dataset_tsv;
    if (path.find('/') == std::string::npos) {
      path = FLAGS_dataset_dir + "/" + path;
    }

    auto t0 = Clock::now();
    auto [n_file, tmax_file, qlo_file, qhi_file, iv_edges] =
        LoadIntervalEdgesFromTSV_TemporalGraph<Weight>(
            path, FLAGS_dataset_n_override, FLAGS_dataset_tmax_override);

   auto ttt0 = Clock::now();
   cout<<SecondsSince(t0,ttt0)<<endl;

    auto bi_edges = MakeBidirectional(iv_edges);
       auto ttt1 = Clock::now();
   cout<<SecondsSince(ttt0,ttt1)<<endl;
    G = Graph(n_file, bi_edges);
   auto ttt2 = Clock::now();
   cout<<SecondsSince(ttt1,ttt2)<<endl;
    parlay::sequence<size_t> deg(n_file);
    for (uintV u = 0; u < n_file; u++) deg[u] = G.get_edges_ref(u).size();
    source = ArgMaxOutDegree(deg);
       auto ttt3 = Clock::now();
   cout<<SecondsSince(ttt2,ttt3)<<endl;

    auto t1 = Clock::now();

    n = n_file;
    tmax = tmax_file;
    query_lo = qlo_file;
    query_hi = qhi_file;

    m = (uint64_t)G.num_edges();
    build_s = SecondsSince(t0, t1);

    std::cout << "[dataset_mode_tsv] file=" << path << " n=" << n
              << " inferred_tmax=" << tmax << " query_range=[" << query_lo
              << "," << query_hi << "]"
              << " edges(intervals)=" << (uint64_t)iv_edges.size()
              << " graph_m=" << m << " source=maxdeg=" << source
              << " outdeg=" << G.get_edges_ref(source).size()
              << " bidirectional=true\n";

  } else if (!FLAGS_dataset_bin.empty()) {
    std::string path = FLAGS_dataset_bin;
    if (path.find('/') == std::string::npos) {
      path = FLAGS_dataset_dir + "/" + path;
    }

    auto t0 = Clock::now();
    auto [n_file, tmax_file, qlo_file, qhi_file, iv_edges] =
        LoadIntervalEdgesFromBin_TemporalGraph<Weight>(
            path, FLAGS_dataset_shuffle_ts, FLAGS_dataset_max_updates,
            FLAGS_dataset_tmax_override);
   auto ttt0 = Clock::now();
   cout<<SecondsSince(t0,ttt0)<<endl;
    auto bi_edges = MakeBidirectional(iv_edges);
    G = Graph(n_file, bi_edges);
   auto ttt1 = Clock::now();
   cout<<SecondsSince(ttt0,ttt1)<<endl;
    parlay::sequence<size_t> deg(n_file);
    for (uintV u = 0; u < n_file; u++) deg[u] = G.get_edges_ref(u).size();
    source = ArgMaxOutDegree(deg);

    auto t1 = Clock::now();

    n = n_file;
    tmax = tmax_file;
    query_lo = qlo_file;
    query_hi = qhi_file;

    m = (uint64_t)G.num_edges();
    build_s = SecondsSince(t0, t1);

    std::cout << "[dataset_mode_bin] file=" << path << " n=" << n
              << " inferred_tmax=" << tmax << " query_range=[" << query_lo
              << "," << query_hi << "]"
              << " edges(intervals)=" << (uint64_t)iv_edges.size()
              << " graph_m=" << m << " source=maxdeg=" << source
              << " outdeg=" << G.get_edges_ref(source).size()
              << " bidirectional=true\n";

  } else {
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
      edges.push_back(Edge{u, v, (Weight)i, {st, ed}});
    }

    if (FLAGS_bidirectional) {
      edges = MakeBidirectional(edges);
    }

    G = Graph(n, edges);

    auto t_build1 = Clock::now();
    build_s = SecondsSince(t_build0, t_build1);

    query_lo = 0;
    query_hi = (tmax == 0) ? 0 : (tmax - 1);
  }

  // -------------------- query times --------------------
  const uint64_t q = (FLAGS_q == 0 ? 50 : FLAGS_q);
  std::mt19937 rng_q(FLAGS_seed ^ 0x9e3779b9u);
  std::uniform_int_distribution<uintT> dist_tq(query_lo, query_hi);

  std::vector<uintT> ts(q);
  for (uint64_t i = 0; i < q; i++) ts[i] = dist_tq(rng_q);

  // -------------------- pred dispatch (NO std::function) --------------------
  PredKind pk = ParsePredKind(FLAGS_pred);
  

  switch (pk) {
    case PredKind::None: {
      auto pred = [](const Edge&) { return true; };
      RunBenchWithPred<Graph, Edge>(G, n, tmax, m, source, build_s, query_lo,
                                   query_hi, ts, pred);
      break;
    }
    case PredKind::EvenV: {
      auto pred = [](const Edge& e) { return (e.v & 1u) == 0u; };
      RunBenchWithPred<Graph, Edge>(G, n, tmax, m, source, build_s, query_lo,
                                   query_hi, ts, pred);
      break;
    }
    case PredKind::EvenW: {
      auto pred = [](const Edge& e) { return (e.w & 1u) == 0u; };
      RunBenchWithPred<Graph, Edge>(G, n, tmax, m, source, build_s, query_lo,
                                   query_hi, ts, pred);
      break;
    }
    case PredKind::VLtHalf: {
      const uintV half = n / 2;
      auto pred = [half](const Edge& e) { return e.v < half; };
      RunBenchWithPred<Graph, Edge>(G, n, tmax, m, source, build_s, query_lo,
                                   query_hi, ts, pred);
      break;
    }
    default: {
      auto pred = [](const Edge&) { return true; };
      RunBenchWithPred<Graph, Edge>(G, n, tmax, m, source, build_s, query_lo,
                                   query_hi, ts, pred);
      break;
    }
  }

  return 0;
}

/*
# synthetic
OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8 \
PARLAY_NUM_THREADS=8 ./interval_graph_bfs -q 100 -n=200000 --max_len=200000

# dataset mode
OMP_NUM_THREADS=8 MKL_NUM_THREADS=8 OPENBLAS_NUM_THREADS=8 NUMEXPR_NUM_THREADS=8 \
PARLAY_NUM_THREADS=8 ./interval_graph_bfs --dataset_bin=antarctica.bin -q 50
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