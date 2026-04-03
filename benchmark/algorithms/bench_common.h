#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "gflags/gflags.h"
#include "io.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "temporal_graph.h"
#include "utils/atomic.h"
#include "temporal_graph.h"
#include "interval_tree.h"

// --------------- Common gflags ---------------

DEFINE_string(input, "", "path to input graph file (.txt or .bin)");
DEFINE_string(format, "txt", "input format: 'txt' or 'bin'");
DEFINE_uint32(ts_start, 0, "temporal window start timestamp");
DEFINE_uint32(ts_end, UINT32_MAX, "temporal window end timestamp");
DEFINE_uint32(tmax_override, 0,
              "if >0, override inferred tmax=max_ts+1 when converting "
              "timestamp .bin to interval edges");
DEFINE_uint32(source, 0, "source vertex (for BFS, SSSP)");
DEFINE_uint32(rounds, 5, "number of benchmark rounds");
DEFINE_bool(bidirectional, true, "add reverse edges for undirected semantics");
DEFINE_string(graph_type, "timestamp","temporal graph type: 'timestamp' or 'interval'");

// --------------- Type aliases ---------------

using Weight = int;
using TGraph = TemporalTimestampGraph<Weight, CSR<Weight, Timestamp>>;
using TEdge = TemporalEdge<Weight, Timestamp>;
using Pred = TemporalPredicate<Timestamp, TEdge>;



using IvGraph = TemporalGraph<Weight, TimeInterval, IntervalTreeContainer<Weight>>;
using IvEdge  = TemporalEdge<Weight, TimeInterval>;
using IvPred  = TemporalPredicate<TimeInterval, IvEdge>;

// Sentinel for "no vertex" in edge_map results.
constexpr uintV kNoVertex = UINT32_MAX;

// --------------- Timer ---------------

using Clock = std::chrono::steady_clock;

inline double SecondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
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
    return TGraph(n, edges);
  } else if (FLAGS_format == "bin") {
    auto [tuples, n_raw] =
        IO::get_unweighted_graph_edges_signal<uint32_t, uint32_t>(
            FLAGS_input, /*shuffle=*/false, /*max_edges_to_read=*/-1);
    uintV n = (uintV)n_raw;
    size_t num_tuples = tuples.size();
    size_t total = FLAGS_bidirectional ? num_tuples * 2 : num_tuples;
    parlay::sequence<TEdge> edges(total);
    parlay::parallel_for(0, num_tuples, [&](size_t i) {
      auto [u, v, ts] = tuples[i];
      edges[i] = {(uintV)u, (uintV)v, 1, (Timestamp)ts};
      if (FLAGS_bidirectional) {
        edges[num_tuples + i] = {(uintV)v, (uintV)u, 1, (Timestamp)ts};
      }
    });
    return TGraph(n, edges);
  } else {
    std::cerr << "Error: unknown --format=" << FLAGS_format
              << " (use 'txt' or 'bin')\n";
    std::exit(1);
  }
}

inline IvGraph LoadIntervalGraph() {
  if (FLAGS_input.empty()) {
    std::cerr << "Error: --input is required\n";
    std::exit(1);
  }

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

    return IvGraph(max_v + 1, edges);
  } else if (FLAGS_format == "bin") {
    auto [updates, n_raw] =
        IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
            FLAGS_input, /*shuffle=*/false, /*max_edges_to_read=*/-1);
    if (updates.empty()) {
      std::cerr << "Error: dataset has 0 updates: " << FLAGS_input << "\n";
      std::exit(1);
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

    const uint32_t max_ts_raw = (uint32_t)std::get<3>(updates.back());
    const uint32_t inferred_tmax =
        (FLAGS_tmax_override > 0) ? FLAGS_tmax_override : (max_ts_raw + 1u);
    if (inferred_tmax == 0) {
      std::cerr << "Error: inferred_tmax==0 for " << FLAGS_input << "\n";
      std::exit(1);
    }

    parlay::sequence<IvEdge> edges;
    edges.reserve(updates.size() / 2 + 1);

    auto push_interval = [&](uint32_t u, uint32_t v, uint32_t st,
                             uint32_t ed) {
      if (st > ed) return;
      if (st >= inferred_tmax) return;
      if (ed >= inferred_tmax) ed = inferred_tmax - 1;
      edges.push_back({(uintV)u, (uintV)v, 1, {(uintT)st, (uintT)ed}});
    };

    uint32_t cur_u = (uint32_t)std::get<0>(updates[0]);
    uint32_t cur_v = (uint32_t)std::get<1>(updates[0]);
    bool active = false;
    uint32_t cur_st = 0;

    auto flush_edge = [&]() {
      if (active) {
        push_interval(cur_u, cur_v, cur_st, inferred_tmax - 1u);
        active = false;
      }
    };

    for (size_t i = 0; i < updates.size(); ++i) {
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
      } else if (active) {
        uint32_t ed = (ts == 0) ? 0u : (ts - 1u);
        push_interval(cur_u, cur_v, cur_st, ed);
        active = false;
      }
    }
    flush_edge();

    if (FLAGS_bidirectional) {
      size_t orig = edges.size();
      edges.resize(orig * 2);
      parlay::parallel_for(0, orig, [&](size_t i) {
        edges[orig + i] = {edges[i].v, edges[i].u, edges[i].w,
                           edges[i].temporal_info};
      });
    }

    return IvGraph((uintV)n_raw, edges);
  } else {
    std::cerr << "Error: unknown interval --format=" << FLAGS_format
              << " (use 'iv_tsv' or 'bin')\n";
    std::exit(1);
  }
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
