// tools/bin2intervals.cpp
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "gflags/gflags.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "io.h"

// -------- flags --------
DEFINE_string(in, "", "input .bin update file path");
DEFINE_string(out, "", "output interval edge list path (tsv: u v st ed)");
DEFINE_bool(shuffle, false, "pass shuffle=true into IO reader (usually false)");
DEFINE_int64(max_updates, -1, "max updates to read (-1 = all)");
DEFINE_uint32(tmax_override, 0, "if >0, override inferred tmax=max_ts+1");
DEFINE_bool(drop_self_loops, false, "if true, skip edges u==v");
DEFINE_bool(make_bidirectional, false,
            "if true, also output reversed intervals (v u st ed)");
DEFINE_bool(require_sorted_by_ts_only, false,
            "if true, only sort by ts (NOT recommended; keep false)");
DEFINE_bool(write_header, false, "if true, write a header line");

// Utility: stable clamp to [0, tmax-1]
static inline uint32_t ClampEd(uint32_t ed, uint32_t tmax) {
  if (tmax == 0) return 0;
  if (ed >= tmax) return tmax - 1;
  return ed;
}

int main(int argc, char** argv) {
  try {
    gflags::ParseCommandLineFlags(&argc, &argv, true);

    if (FLAGS_in.empty()) {
      std::cerr << "ERROR: --in is required\n";
      return 1;
    }
    if (FLAGS_out.empty()) {
      std::cerr << "ERROR: --out is required\n";
      return 1;
    }

    // Read updates: tuple(u, v, op, ts), plus n_nodes
    // NOTE: this matches your benchmark code usage.
    auto [updates, n_nodes] =
        IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
            FLAGS_in, FLAGS_shuffle, FLAGS_max_updates);

    if (updates.empty()) {
      std::cerr << "ERROR: dataset has 0 updates: " << FLAGS_in << "\n";
      return 1;
    }

    // Determine inferred tmax
    // First sort by ts to get min/max quickly (or just scan).
    uint32_t min_ts_raw = (uint32_t)std::get<3>(updates[0]);
    uint32_t max_ts_raw = min_ts_raw;
    for (size_t i = 1; i < updates.size(); i++) {
      uint32_t ts = (uint32_t)std::get<3>(updates[i]);
      if (ts < min_ts_raw) min_ts_raw = ts;
      if (ts > max_ts_raw) max_ts_raw = ts;
    }

    const uint32_t inferred_tmax =
        (FLAGS_tmax_override > 0) ? (uint32_t)FLAGS_tmax_override
                                  : (max_ts_raw + 1u);

    if (inferred_tmax == 0) {
      std::cerr << "ERROR: inferred_tmax==0 (check timestamps / override)\n";
      return 1;
    }

    // Sort updates so that for each (u,v), events are in increasing time
    // order. Your benchmark does:
    //  1) integer_sort by ts
    //  2) then sort by (u,v,ts)
    // That is fine; here we can do one sort by (u,v,ts) directly.
    if (FLAGS_require_sorted_by_ts_only) {
      parlay::integer_sort_inplace(
          updates, [&](auto const& t) { return (uint64_t)std::get<3>(t); });
    } else {
      parlay::sort_inplace(updates, [](auto const& a, auto const& b) {
        uint32_t au = (uint32_t)std::get<0>(a), av = (uint32_t)std::get<1>(a);
        uint32_t bu = (uint32_t)std::get<0>(b), bv = (uint32_t)std::get<1>(b);
        uint32_t at = (uint32_t)std::get<3>(a), bt = (uint32_t)std::get<3>(b);
        if (au != bu) return au < bu;
        if (av != bv) return av < bv;
        return at < bt;
      });
    }

    std::ofstream out(FLAGS_out);
    if (!out) throw std::runtime_error("failed to open output: " + FLAGS_out);

    if (FLAGS_write_header) out << "u\tv\tst\ted\n";

    auto emit_interval =
        [&](uint32_t u, uint32_t v, uint32_t st, uint32_t ed) {
          if (FLAGS_drop_self_loops && u == v) return;
          if (st > ed) return;
          if (st >= inferred_tmax) return;

          ed = ClampEd(ed, inferred_tmax);
          if (st > ed) return;

          out << u << "\t" << v << "\t" << st << "\t" << ed << "\n";
          if (FLAGS_make_bidirectional) {
            out << v << "\t" << u << "\t" << st << "\t" << ed << "\n";
          }
        };

    // Sweep per (u,v)
    uint32_t cur_u = (uint32_t)std::get<0>(updates[0]);
    uint32_t cur_v = (uint32_t)std::get<1>(updates[0]);
    bool active = false;
    uint32_t cur_st = 0;

    auto flush_open = [&]() {
      if (active) {
        emit_interval(cur_u, cur_v, cur_st, inferred_tmax - 1u);
        active = false;
      }
    };

    for (size_t i = 0; i < updates.size(); i++) {
      uint32_t u = (uint32_t)std::get<0>(updates[i]);
      uint32_t v = (uint32_t)std::get<1>(updates[i]);
      IO::UpdateInfo op = (IO::UpdateInfo)std::get<2>(updates[i]);
      uint32_t ts = (uint32_t)std::get<3>(updates[i]);

      if (u != cur_u || v != cur_v) {
        flush_open();
        cur_u = u;
        cur_v = v;
        active = false;
      }

      if (op == IO::UpdateInfo::INSERT) {
        if (!active) {
          active = true;
          cur_st = ts;
        } else {
          // already active: ignore duplicate insert
          // (If you want stricter data checking, change to assert/throw)
        }
      } else {  // DELETE
        if (active) {
          uint32_t ed = (ts == 0) ? 0u : (ts - 1u);
          emit_interval(cur_u, cur_v, cur_st, ed);
          active = false;
        } else {
          // delete without active insert: ignore
        }
      }
    }
    flush_open();

    out.flush();
    std::cerr << "[bin2intervals] in=" << FLAGS_in
              << " out=" << FLAGS_out
              << " n_nodes=" << n_nodes
              << " updates=" << updates.size()
              << " inferred_tmax=" << inferred_tmax
              << " ts_range=[" << min_ts_raw << "," << max_ts_raw << "]"
              << " bidir=" << (FLAGS_make_bidirectional ? "true" : "false")
              << "\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "ERROR: " << e.what() << "\n";
    return 1;
  }
}
/*
./bin2intervals \
  --in=../../dataset/antarctica.bin \
  --out=../../dataset/antarctica.iv.tsv \
  --shuffle=false \
  --max_updates=-1
*/
