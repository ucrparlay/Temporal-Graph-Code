#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <unordered_set>
#include <vector>

#include "gflags/gflags.h"
#include "io.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "temporal_graph.h"
#include "utils/atomic.h"
#include "containers/interval_tree.h"
#include "containers/optimized_interval_tree.h"
#include "containers/blocked_cpam_container.h"
#include "containers/cover_filter_cpam_container.h"
#include "utils/temporal_bfs_profile.h"

// --------------- Common gflags ---------------

DEFINE_string(input, "", "path to input graph file (.txt or .bin)");
DEFINE_string(format, "txt", "input format: 'txt' or 'bin'");
DEFINE_uint32(ts_start, 0, "temporal window start timestamp");
DEFINE_uint32(ts_end, UINT32_MAX, "temporal window end timestamp");
DEFINE_string(ts_start_seq, "",
              "optional comma-separated timestamp/window starts, e.g., "
              "'10' or '10,20,30'; if set, overrides --ts_start");

DEFINE_string(ts_end_seq, "",
              "optional comma-separated timestamp/window ends, e.g., "
              "'15' or '15,25,35'; if empty while --ts_start_seq is set, "
              "each start is treated as a single-point query");
DEFINE_uint32(tmax_override, 0,
              "if >0, override inferred tmax=max_ts+1 when converting "
              "timestamp .bin to interval edges");
DEFINE_uint32(source, 0, "source vertex (for BFS, SSSP); ignored when num_sources>1");
DEFINE_uint32(rounds, 5, "number of timed benchmark rounds (after warmup)");
DEFINE_uint32(warmup_rounds, 1,
              "number of warmup rounds executed before timed rounds (not "
              "counted in avg_time_s)");
DEFINE_uint32(num_sources, 1,
              "number of BFS source vertices to evaluate; sources are picked "
              "deterministically from --source_seed so static/temporal/interval "
              "binaries use the SAME source set when n is the same");
DEFINE_uint32(top_sources, 0,
              "if num_sources>1, average over the top-K sources ranked by "
              "BFS reached count (most non-trivial runs); 0 = use all");
DEFINE_uint32(source_seed, 42,
              "RNG seed for deterministic multi-source selection");
DEFINE_bool(bidirectional, true, "add reverse edges for undirected semantics");
DEFINE_string(graph_type, "timestamp",
              "temporal graph type: 'timestamp', 'interval', or 'both'; "
              "default is 'both'");
DEFINE_string(interval_container, "interval_tree",
              "interval graph container: 'interval_tree' or 'cpam'");
DEFINE_uint64(cpam_target_k, 32,
              "Target checkpoint count K for CoverFilterCPAMContainer "
              "(adaptive W = max(131072, ceil(2m/K))).");
DEFINE_uint64(cpam_fixed_w, 0,
              "If >0, override adaptive window size W for CoverFilterCPAMContainer.");
DEFINE_bool(cpam_store_dirty, true,
            "Store per-window modified-edge lists for single-pass CSR extraction in CPAM.");

// --------------- Type aliases ---------------

using Weight = int;
using TGraph = TemporalTimestampGraph<Weight, CSR<Weight, Timestamp>>;
using TEdge = TemporalEdge<Weight, Timestamp>;
using Pred = TemporalPredicate<Timestamp, TEdge>;

// Default interval-graph containers evaluated in the paper:
//   - ParTG-IT   : OptimizedIntervalTreeContainer (flat-array blocked interval tree)
//   - ParTG-CPAM : CoverFilterCPAMContainer (cover-and-filter persistent CPAM, K=32, IB=64, OB=16)
// Legacy reference containers (IntervalTreeContainer, CPAMContainer) remain in
// include/containers/{interval_tree,blocked_cpam_container}.h.
using IvGraph =
    TemporalGraph<Weight, TimeInterval, OptimizedIntervalTreeContainer<Weight>>;
using IvGraphCPAM =
    TemporalGraph<Weight, TimeInterval,
                  CoverFilterCPAMContainer<Weight, TimeInterval, 64, 16>>;
using IvGraphLegacyIT =
    TemporalGraph<Weight, TimeInterval, IntervalTreeContainer<Weight>>;
using IvGraphLegacyCPAM =
    TemporalGraph<Weight, TimeInterval, CPAMContainer<Weight, TimeInterval>>;
using IvEdge  = TemporalEdge<Weight, TimeInterval>;
using IvPred  = TemporalPredicate<TimeInterval, IvEdge>;

// Sentinel for "no vertex" in edge_map results.
constexpr uintV kNoVertex = UINT32_MAX;

struct TimeWindow {
  uint32_t start;
  uint32_t end;
};

inline std::vector<uint32_t> ParseUint32Csv(const std::string& s,
                                            const char* flag_name) {
  std::vector<uint32_t> vals;
  std::stringstream ss(s);
  std::string tok;

  while (std::getline(ss, tok, ',')) {
    if (tok.empty()) {
      std::cerr << "Error: empty token in --" << flag_name << "=" << s << "\n";
      std::exit(1);
    }

    size_t pos = 0;
    unsigned long long x = 0;
    try {
      x = std::stoull(tok, &pos);
    } catch (...) {
      std::cerr << "Error: invalid uint32 token '" << tok
                << "' in --" << flag_name << "=" << s << "\n";
      std::exit(1);
    }

    if (pos != tok.size() || x > UINT32_MAX) {
      std::cerr << "Error: invalid uint32 token '" << tok
                << "' in --" << flag_name << "=" << s << "\n";
      std::exit(1);
    }

    vals.push_back((uint32_t)x);
  }

  if (vals.empty()) {
    std::cerr << "Error: --" << flag_name << " is empty\n";
    std::exit(1);
  }

  return vals;
}

inline std::vector<TimeWindow> GetTimeWindowsFromFlags() {
  // Fully backward-compatible path.
  if (FLAGS_ts_start_seq.empty() && FLAGS_ts_end_seq.empty()) {
    if (FLAGS_ts_start > FLAGS_ts_end) {
      std::cerr << "Error: --ts_start must be <= --ts_end\n";
      std::exit(1);
    }
    return {{FLAGS_ts_start, FLAGS_ts_end}};
  }

  std::vector<uint32_t> starts;
  std::vector<uint32_t> ends;

  if (!FLAGS_ts_start_seq.empty()) {
    starts = ParseUint32Csv(FLAGS_ts_start_seq, "ts_start_seq");
  } else {
    starts = {FLAGS_ts_start};
  }

  if (!FLAGS_ts_end_seq.empty()) {
    ends = ParseUint32Csv(FLAGS_ts_end_seq, "ts_end_seq");
  } else {
    // Important: if user gives only --ts_start_seq, treat it as point queries.
    // Example: --ts_start_seq=10,20,30 means [10,10], [20,20], [30,30].
    if (!FLAGS_ts_start_seq.empty()) {
      ends = starts;
    } else {
      ends = {FLAGS_ts_end};
    }
  }

  // Broadcast one side if needed.
  // Example: --ts_start_seq=10,20,30 --ts_end_seq=100
  // gives [10,100], [20,100], [30,100].
  if (starts.size() == 1 && ends.size() > 1) {
    starts.assign(ends.size(), starts[0]);
  }
  if (ends.size() == 1 && starts.size() > 1) {
    ends.assign(starts.size(), ends[0]);
  }

  if (starts.size() != ends.size()) {
    std::cerr << "Error: --ts_start_seq and --ts_end_seq must have the same "
              << "length, unless one side has length 1 for broadcasting\n";
    std::exit(1);
  }

  std::vector<TimeWindow> windows;
  windows.reserve(starts.size());

  for (size_t i = 0; i < starts.size(); i++) {
    if (starts[i] > ends[i]) {
      std::cerr << "Error: invalid time window [" << starts[i]
                << ", " << ends[i] << "] at index " << i << "\n";
      std::exit(1);
    }
    windows.push_back({starts[i], ends[i]});
  }

  return windows;
}
// --------------- Edge multiplicity / duplicate-edge stats ---------------
//
// Counts how many (u, v) directed pairs collapse on a multigraph. For each
// final edge list (after any bidirectional doubling) we sort canonical
// keys = (u << 32) | v and count adjacent equals.
//
//   total_edges          : edges.size()
//   unique_directed_edges: distinct (u, v) pairs in `edges`
//   duplicate_edges      : total_edges - unique_directed_edges
//
// Use this to spot multi-edge–heavy datasets (e.g. nyc_yellow_taxi) where
// BFS visits very few vertices but spends a lot of time chasing parallel
// edges between the same vertex pair.
struct EdgeDupStats {
  size_t total_edges;
  size_t unique_directed_edges;
  size_t duplicate_edges;
  double stats_s;
};

template <class EdgeSeq>
inline EdgeDupStats ComputeEdgeDupStats(const EdgeSeq& edges) {
  auto t0 = Clock::now();
  size_t total = edges.size();
  if (total == 0) {
    auto t1 = Clock::now();
    return {0, 0, 0, SecondsSince(t0, t1)};
  }
  auto keys = parlay::tabulate(total, [&](size_t i) -> uint64_t {
    uint64_t u = (uint64_t)edges[i].u;
    uint64_t v = (uint64_t)edges[i].v;
    return (u << 32) | v;
  });
  parlay::integer_sort_inplace(keys, [](uint64_t k) { return k; });
  auto is_first = parlay::tabulate(total, [&](size_t i) -> size_t {
    return (i == 0 || keys[i] != keys[i - 1]) ? 1 : 0;
  });
  size_t unique_dir = parlay::reduce(is_first);
  auto t1 = Clock::now();
  return {total, unique_dir, total - unique_dir, SecondsSince(t0, t1)};
}

template <class EdgeSeq>
inline EdgeDupStats EmitEdgeDupStats(const std::string& kind,
                                     const EdgeSeq& edges) {
  auto s = ComputeEdgeDupStats(edges);
  std::cout << "[graph_stats] kind=" << kind
            << " total_edges=" << s.total_edges
            << " unique_directed_edges=" << s.unique_directed_edges
            << " duplicate_edges=" << s.duplicate_edges
            << " stats_s=" << s.stats_s << "\n";
  return s;
}

// --------------- Predicate builder ---------------

inline std::vector<Pred> MakeWindowPredicates(Timestamp ts_start,
                                              Timestamp ts_end) {
  return {Pred::Between(ts_start, ts_end)};
}

inline std::vector<IvPred> MakeIntervalPredicates(uint32_t ts_start,
                                                  uint32_t ts_end) {
  if (ts_start == ts_end) {
    return {IvPred::Cover(ts_start)};
  }
  // Overlap: interval [l, r] overlaps [ts_start, ts_end] iff l <= ts_end && r >= ts_start
  return {IvPred::Custom([ts_start, ts_end](const IvEdge& e) {
    return e.temporal_info.first <= ts_end && e.temporal_info.second >= ts_start;
  })};
}
// --------------- Graph loading ---------------

inline TGraph LoadTimestampGraph() {
  if (FLAGS_input.empty()) {
    std::cerr << "Error: --input is required\n";
    std::exit(1);
  }

  if (FLAGS_format == "txt") {
    auto [n, edges] = ReadTemporalGraphFromTxt(FLAGS_input);
    if (FLAGS_bidirectional) {
      size_t orig_size = edges.size();
      edges.resize(orig_size * 2);
      parlay::parallel_for(0, orig_size, [&](size_t i) {
        edges[orig_size + i] = {edges[i].v, edges[i].u, edges[i].w,
                                edges[i].temporal_info};
      });
    }
    auto t4 = Clock::now();
    auto tg= TGraph(n, edges);
    auto t5= Clock::now();
    std::cout<<SecondsSince(t4, t5)<<" seconds to build timestamp graph for " << FLAGS_input << "\n";
    return tg;
  } else if (FLAGS_format == "bin") {
    auto [tuples, n_raw] =
        IO::get_unweighted_graph_edges_signal<uint32_t, uint32_t>(
            FLAGS_input, /*shuffle=*/false, /*max_edges_to_read=*/-1);
    uintV n = (uintV)n_raw;
    size_t num_tuples = tuples.size();
    size_t total = FLAGS_bidirectional ? num_tuples * 2 : num_tuples;
    parlay::sequence<TEdge> edges(total);
      
    auto t3 = Clock::now();
    parlay::parallel_for(0, num_tuples, [&](size_t i) {
      auto [u, v, ts] = tuples[i];
      edges[i] = {(uintV)u, (uintV)v, 1, (Timestamp)ts};
      if (FLAGS_bidirectional) {
        edges[num_tuples + i] = {(uintV)v, (uintV)u, 1, (Timestamp)ts};
      }
    });
    auto t4 = Clock::now();
    auto tg= TGraph(n, edges);
    auto t5= Clock::now();
    std::cout<<SecondsSince(t4, t5)<<" seconds to build timestamp graph for " << FLAGS_input << "\n";
    return tg;
  } else {
    std::cerr << "Error: unknown --format=" << FLAGS_format
              << " (use 'txt' or 'bin')\n";
    std::exit(1);
  }
}

template <class Graph>
inline Graph LoadIntervalGraphAs() {
  if (FLAGS_input.empty()) {
    std::cerr << "Error: --input is required\n";
    std::exit(1);
  }
  auto t0 = Clock::now();
  if (FLAGS_format == "iv_tsv") {
    std::ifstream in(FLAGS_input);
    if (!in) {
      std::cerr << "Error: failed to open " << FLAGS_input << "\n";
      std::exit(1);
    }

    parlay::sequence<IvEdge> edges;
    uintV max_v = 0;

    std::string line;
    while (std::getline(in, line)) {
      if (line.empty() || line[0] == '#') continue;
      for (char& c : line) if (c == ',') c = ' ';

      std::istringstream iss(line);
      uint32_t u, v, st, ed;
      if (!(iss >> u >> v >> st >> ed)) continue;
      if (st > ed) continue;

      edges.push_back({(uintV)u, (uintV)v, 1, {(uintT)st, (uintT)ed}});
      max_v = std::max<uintV>(max_v, std::max<uintV>(u, v));
    }

   if (FLAGS_bidirectional) {
      size_t orig = edges.size();
      edges.resize(orig * 2);
      parlay::parallel_for(0, orig, [&](size_t i) {
        edges[orig + i] = {edges[i].v, edges[i].u, edges[i].w,
                           edges[i].temporal_info};
      });
   }

    return Graph(max_v + 1, edges);
  } else if (FLAGS_format == "bin") {
    auto [updates, n_raw] =
        IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
            FLAGS_input, /*shuffle=*/false, /*max_edges_to_read=*/-1);

      auto t1 = Clock::now();
      std::cout<<SecondsSince(t0, t1)<<" seconds to read raw updates from " << FLAGS_input << "\n";

    if (updates.empty()) {
      std::cerr << "Error: dataset has 0 updates: " << FLAGS_input << "\n";
      std::exit(1);
    }


    parlay::stable_integer_sort_inplace(updates, [&](auto const& x) -> uint64_t {
      uint64_t t  = (uint32_t)std::get<3>(x);
      uint64_t op = (uint32_t)std::get<2>(x);
      return (t << 1) | op;   // secondary key: (t, op)
    });

    parlay::stable_integer_sort_inplace(updates, [&](auto const& x) -> uint64_t {
      uint64_t u = (uint32_t)std::get<0>(x);
      uint64_t v = (uint32_t)std::get<1>(x);
      return (u << 32) | v;   // primary key: (u, v)
    });
    
    auto t2 = Clock::now();
    std::cout<<SecondsSince(t1, t2)<<" seconds to sort updates by (u,v,t) for " << FLAGS_input << "\n";

    const uint32_t max_ts_raw = (uint32_t)-1;
    const uint32_t inferred_tmax =
        (FLAGS_tmax_override > 0) ? FLAGS_tmax_override : (max_ts_raw);
    if (inferred_tmax == 0) {
      std::cerr << "Error: inferred_tmax==0 for " << FLAGS_input << "\n";
      std::exit(1);
    }

    auto make_interval = [&](uint32_t u, uint32_t v, uint32_t st, uint32_t ed)
        -> IvEdge {
      return {(uintV)u, (uintV)v, 1, {(uintT)st, (uintT)ed}};
    };

    // 
    auto is_group_start = parlay::tabulate(updates.size(), [&](size_t i) -> bool {
      if (i == 0) return true;
      return std::get<0>(updates[i]) != std::get<0>(updates[i - 1]) ||
            std::get<1>(updates[i]) != std::get<1>(updates[i - 1]);
    });

    auto group_starts = parlay::pack_index<size_t>(
        parlay::tabulate(updates.size(), [&](size_t i) { return is_group_start[i]; }));

    auto edge_groups = parlay::tabulate(group_starts.size(), [&](size_t gi) {
      size_t l = group_starts[gi];
      size_t r = (gi + 1 < group_starts.size()) ? group_starts[gi + 1] : updates.size();

      uint32_t u = (uint32_t)std::get<0>(updates[l]);
      uint32_t v = (uint32_t)std::get<1>(updates[l]);

      parlay::sequence<IvEdge> local;
      local.reserve((r - l) / 2 + 1);

      auto push_interval_local = [&](uint32_t st, uint32_t ed) {
        if (st > ed) return;
        if (st >= inferred_tmax) return;
        if (ed >= inferred_tmax) ed = inferred_tmax - 1;
        local.push_back(make_interval(u, v, st, ed));
      };

      // Treat INSERT/DELETE as FIFO matching so intervals within each (u,v)
      // are generated in nondecreasing start-time order.
      std::deque<uint32_t> open;
      // no reserve for deque

      for (size_t i = l; i < r; ++i) {
        IO::UpdateInfo op = (IO::UpdateInfo)std::get<2>(updates[i]);
        uint32_t ts = (uint32_t)std::get<3>(updates[i]);

        if (op == IO::UpdateInfo::INSERT) {
          open.push_back(ts);
        } else {
          if (!open.empty()) {
            uint32_t st = open.front();
            open.pop_front();

            uint32_t ed = (ts == 0) ? 0u : (ts - 1u);
            push_interval_local(st, ed);
          }
        }
      }

      while (!open.empty()) {
        uint32_t st = open.front();
        open.pop_front();
        push_interval_local(st, inferred_tmax - 1u);
      }
      return local;
    });

    parlay::sequence<IvEdge> edges = parlay::flatten(edge_groups);

    if (FLAGS_bidirectional) {
      size_t orig = edges.size();
      edges.resize(orig * 2);
      parlay::parallel_for(0, orig, [&](size_t i) {
        edges[orig + i] = {edges[i].v, edges[i].u, edges[i].w,
                           edges[i].temporal_info};
      });
    }
    auto t3 = Clock::now();
    std::cout<<SecondsSince(t2, t3)<<" seconds to convert sorted updates to intervals for " << FLAGS_input << "\n";
    auto g=Graph((uintV)n_raw, edges);
      auto t4 = Clock::now();
      std::cout<<SecondsSince(t3, t4)<<" seconds to build interval graph from intervals for " << FLAGS_input << "\n";
    return g;
  } else {
    std::cerr << "Error: unknown interval --format=" << FLAGS_format
              << " (use 'iv_tsv' or 'bin')\n";
    std::exit(1);
  }
}
  inline IvGraph LoadIntervalGraph() {
    return LoadIntervalGraphAs<IvGraph>();
  }
  inline IvGraphCPAM LoadIntervalGraphCPAM() {
    CFCPAMDefaults::W = FLAGS_cpam_fixed_w;
    CFCPAMDefaults::target_k = FLAGS_cpam_target_k;
    CFCPAMDefaults::store_dirty = FLAGS_cpam_store_dirty;
    return LoadIntervalGraphAs<IvGraphCPAM>();
  }
// --------------- All vertices helper ---------------

inline VertexSet AllVertices(uintV n) {
  return parlay::tabulate<uintV>(n, [](size_t i) { return (uintV)i; });
}

// --------------- Max degree vertex ---------------

inline uintV MaxDegreeVertex(const TGraph& G,
                              const std::vector<Pred>& preds) {
  VertexSet all = AllVertices(G.num_vertices());
  auto degrees = G.vertex_map(all, [&](uintV u) -> size_t {
    return G.num_neighbors(u, preds);
  });

  uintV best = 0;
  for (uintV u = 1; u < G.num_vertices(); u++) {
    if (degrees[u] > degrees[best]) best = u;
  }
  return best;
}

// --------------- Warmup helper (non-BFS algorithms) ---------------
//
// Runs FLAGS_warmup_rounds untimed iterations of `fn`, printing a warmup
// line each iteration so logs can be inspected. The result returned by
// `fn` is discarded. Use this immediately before the existing timed
// `for (r=0; r<FLAGS_rounds; r++)` loop in each benchmark binary.

template <class Fn>
inline void RunWarmup(const std::string& tag, Fn&& fn) {
  for (uint32_t w = 0; w < FLAGS_warmup_rounds; w++) {
    auto t0 = Clock::now();
    fn();
    auto t1 = Clock::now();
    std::cout << tag << " warmup=" << w
              << " time_s=" << SecondsSince(t0, t1) << "\n";
  }
}

// --------------- Multi-source picker (BFS) ---------------
//
// Returns a deterministic set of source vertex IDs given (n, num, seed).
// Because all benchmark binaries (temporal/interval/static) load the same
// underlying graph file and share the same num_vertices(), the same
// (num, seed) yields the SAME source set across modes — so cross-mode
// timing comparisons are apples-to-apples.
//
// When num<=1, falls back to {FLAGS_source} for backward compatibility.

inline std::vector<uintV> PickSources(uintV n, uint32_t num, uint32_t seed) {
  if (n == 0) return {};
  if (num <= 1) {
    uintV s = (FLAGS_source < n) ? (uintV)FLAGS_source : (uintV)0;
    return {s};
  }
  std::vector<uintV> out;
  out.reserve(num);
  std::unordered_set<uintV> seen;
  std::mt19937 rng(seed);
  // Cap at n to avoid an infinite loop on tiny graphs.
  uint32_t want = std::min<uint32_t>(num, (uint32_t)n);
  while (out.size() < want) {
    uintV v = (uintV)(rng() % n);
    if (seen.insert(v).second) out.push_back(v);
  }
  return out;
}

// --------------- Multi-source BFS runner ---------------
//
// Per-source result: source vertex, last reached count, and the avg
// time over FLAGS_rounds timed iterations (warmup excluded).

struct BfsSourceResult {
  uintV source;
  size_t reached;
  double avg_time_s;
};

// Runs BFS from each source. For each source it does:
//   - FLAGS_warmup_rounds untimed warmup invocations
//   - FLAGS_rounds timed invocations, accumulating avg_time_s
// `bfs_fn(src)` must execute one BFS and return its reached vertex count.
template <class BfsFn>
inline std::vector<BfsSourceResult> RunBfsAcrossSources(
    const std::string& tag, const std::vector<uintV>& sources, BfsFn&& bfs_fn) {
  std::vector<BfsSourceResult> results;
  results.reserve(sources.size());
  TemporalBFSProfile::Reset();
  for (uintV src : sources) {
    // Warmup
    for (uint32_t w = 0; w < FLAGS_warmup_rounds; w++) {
      auto t0 = Clock::now();
      (void)bfs_fn(src);
      auto t1 = Clock::now();
   //   std::cout << tag << " source=" << src << " warmup=" << w
    //            << " time_s=" << SecondsSince(t0, t1) << "\n";
    }
    // Timed rounds
    double total_time = 0.0;
    size_t last_reached = 0;
    
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      size_t reached = bfs_fn(src);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_reached = reached;
     // std::cout << tag << " source=" << src << " round=" << r
       //         << " reached=" << reached << " time_s=" << elapsed << "\n";
    }
    double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
 //   std::cout << tag << " source=" << src
   //           << " source_avg_time_s=" << avg
     //         << " reached=" << last_reached << "\n";
    results.push_back({src, last_reached, avg});
  }
 //();
  return results;
}

// Picks the top-K sources (largest reached count = most non-trivial BFS
// runs), averages their avg_time_s, and prints the final aggregated
// `avg_time_s=...` line that the run_benchmarks.sh CSV parser greps for.
inline void ReportTopKBfs(const std::string& tag,
                          std::vector<BfsSourceResult>& results,
                          uint32_t top_k_flag) {
  if (results.empty()) {
    std::cout << tag << " avg_time_s=0 reached=0 top_k=0 of 0\n";
    return;
  }
  size_t k = (top_k_flag > 0)
                 ? std::min<size_t>(top_k_flag, results.size())
                 : results.size();
  // Sort descending by reached so the K largest reach counts come first.
  std::partial_sort(results.begin(), results.begin() + k, results.end(),
                    [](const BfsSourceResult& a, const BfsSourceResult& b) {
                      return a.reached > b.reached;
                    });
  double sum_time = 0.0;
  size_t sum_reached = 0;
  for (size_t i = 0; i < k; i++) {
    sum_time += results[i].avg_time_s;
    sum_reached += results[i].reached;
  }
  std::cout << tag << " avg_time_s=" << (sum_time / k)
            << " reached=" << (sum_reached / k)
            << " top_k=" << k << " of " << results.size() << "\n";
}
