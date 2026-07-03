// One process == one graph load. Loops over (window, algo, mode) configs
// and runs each one against the same in-memory graph, bracketing the output
// of each config with [bench_section_begin]/[bench_section_end] markers so a
// driver script can split the combined log back into per-config rows.

#include <sstream>
#include <string>
#include <vector>

#include "algorithms/test/test_bfs.h"
#include "algorithms/test/test_kcore.h"
#include "algorithms/test/test_scc.h"
#include "algorithms/test/test_tcd.h"

DEFINE_string(graph_name, "graph",
              "logical name printed in section markers; defaults to 'graph'");
DEFINE_string(algos, "bfs,kcore_hb",
              "comma-separated list of algorithms to run "
              "(supported: bfs, kcore_hb, kcore_k, tcd, otcd, scc)");
DEFINE_string(modes, "temporal,static",
              "comma-separated list of modes to run "
              "(supported: temporal, static)");
DEFINE_string(window_labels, "",
              "comma-separated labels parallel to --ts_start_seq; if empty, "
              "labels are auto-generated as 'win<i>'");

static std::vector<std::string> SplitCsv(const std::string& s) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string tok;
  while (std::getline(ss, tok, ',')) {
    if (!tok.empty()) out.push_back(tok);
  }
  return out;
}

static void RunTimestampSection(const TGraph& G, const std::string& algo,
                                const std::string& mode, int32_t s, int32_t e) {
  if (algo == "bfs" && mode == "temporal") {
    RunTimestampTemporalBFSBenchmark(G, s, e);
  } else if (algo == "bfs" && mode == "static") {
    RunTimestampStaticBFSBenchmark(G, s, e);
  } else if (algo == "kcore_hb" && mode == "temporal") {
    RunTimestampTemporalKCoreHBBenchmark(G, s, e);
  } else if (algo == "kcore_hb" && mode == "static") {
    RunTimestampStaticKCoreHBBenchmark(G, s, e);
  } else if (algo == "tcd" && mode == "temporal") {
    RunTimestampTemporalTCDBenchmark(G, s, e);
  } else if (algo == "otcd" && mode == "temporal") {
    RunTimestampTemporalOTCDBenchmark(G, s, e);
  } else if ((algo == "tcd" || algo == "otcd") && mode == "static") {
    std::cerr << "[bench_section_skip] " << algo
              << " is temporal-only; skipping static mode\n";
  } else if (algo == "kcore_k" && mode == "temporal") {
    RunTimestampTemporalKCoreKBenchmark(G, s, e);
  } else if (algo == "kcore_k" && mode == "static") {
    RunTimestampStaticKCoreKBenchmark(G, s, e);
  } else if (algo == "scc" && mode == "temporal") {
    RunTimestampTemporalSCCBenchmark(G, s, e);
  } else if (algo == "scc" && mode == "static") {
    RunTimestampStaticSCCBenchmark(G, s, e);
  } else {
    std::cerr << "[bench_section_skip] unsupported algo/mode for timestamp: "
              << algo << "/" << mode << "\n";
  }
}

static void RunIntervalSection(const IvGraph& G, const std::string& algo,
                               const std::string& mode, int32_t s, int32_t e) {
  if (algo == "bfs" && mode == "temporal") {
    RunIntervalTemporalBFSBenchmark(G, s, e);
  } else if (algo == "bfs" && mode == "static") {
    RunIntervalStaticBFSBenchmark(G, s, e);
  } else if (algo == "kcore_hb" && mode == "temporal") {
    RunIntervalTemporalKCoreHBBenchmark(G, s, e);
  } else if (algo == "kcore_hb" && mode == "static") {
    RunIntervalStaticKCoreHBBenchmark(G, s, e);
  } else if (algo == "tcd" || algo == "otcd") {
    std::cerr << "[bench_section_skip] " << algo
              << " is timestamp-only; skipping interval graph\n";
  } else if (algo == "kcore_k" && mode == "temporal") {
    RunIntervalTemporalKCoreKBenchmark(G, s, e);
  } else if (algo == "kcore_k" && mode == "static") {
    RunIntervalStaticKCoreKBenchmark(G, s, e);
  } else if (algo == "scc" && mode == "temporal") {
    RunIntervalTemporalSCCBenchmark(G, s, e);
  } else if (algo == "scc" && mode == "static") {
    RunIntervalStaticSCCBenchmark(G, s, e);
  } else {
    std::cerr << "[bench_section_skip] unsupported algo/mode for interval: "
              << algo << "/" << mode << "\n";
  }
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  if (FLAGS_graph_type != "timestamp" && FLAGS_graph_type != "interval"
      && FLAGS_graph_type != "both") {
    std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
              << " (use 'timestamp', 'interval', or 'both')\n";
    return 1;
  }

  auto algos = SplitCsv(FLAGS_algos);
  auto modes = SplitCsv(FLAGS_modes);
  auto windows = GetTimeWindowsFromFlags();
  if (algos.empty()) { std::cerr << "Error: --algos is empty\n"; return 1; }
  if (modes.empty()) { std::cerr << "Error: --modes is empty\n"; return 1; }

  std::vector<std::string> labels;
  if (FLAGS_window_labels.empty()) {
    labels.reserve(windows.size());
    for (size_t i = 0; i < windows.size(); ++i) {
      labels.push_back("win" + std::to_string(i));
    }
  } else {
    labels = SplitCsv(FLAGS_window_labels);
    if (labels.size() != windows.size()) {
      std::cerr << "Error: --window_labels has " << labels.size()
                << " entries but " << windows.size()
                << " windows were derived from --ts_start_seq/--ts_end_seq\n";
      return 1;
    }
  }

  size_t section_id = 0;
  auto run_block = [&](const std::string& gtype, auto& G, auto run_section_fn) {
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& tw = windows[i];
      const std::string& wl = labels[i];
      for (const auto& algo : algos) {
        for (const auto& mode : modes) {
          std::cout << "[bench_section_begin]"
                    << " section_id=" << section_id
                    << " graph=" << FLAGS_graph_name
                    << " graph_type=" << gtype
                    << " algo=" << algo
                    << " mode=" << mode
                    << " window_label=" << wl
                    << " ts_start=" << tw.start
                    << " ts_end=" << tw.end << "\n"
                    << std::flush;
          run_section_fn(G, algo, mode, (int32_t)tw.start, (int32_t)tw.end);
          std::cout << "[bench_section_end]"
                    << " section_id=" << section_id << "\n"
                    << std::flush;
          ++section_id;
        }
      }
    }
  };

  if (FLAGS_graph_type == "timestamp" || FLAGS_graph_type == "both") {
    std::cout << "\nLoading timestamp graph..." << std::endl;
    auto t0 = Clock::now();
    TGraph G = LoadTimestampGraph();
    auto t1 = Clock::now();
    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=timestamp"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1) << "\n";
    run_block("timestamp", G, RunTimestampSection);
  }

  if (FLAGS_graph_type == "interval" || FLAGS_graph_type == "both") {
    std::cout << "\nLoading interval graph..." << std::endl;
    auto t0 = Clock::now();
    IvGraph G = LoadIntervalGraph();
    auto t1 = Clock::now();
    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=interval"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1) << "\n";
    run_block("interval", G, RunIntervalSection);
  }

  return 0;
}

// Example:
// ./run_benchmarks \
//   --graph_type=timestamp --graph_name=bluesky \
//   --input=/data/.../bluesky.bin --format=bin \
//   --ts_start_seq=0,500 --ts_end_seq=250,1000 \
//   --window_labels=0-25pct,50-100pct \
//   --algos=bfs,kcore_hb --modes=temporal,static \
//   --rounds=3 --warmup_rounds=1 --bidirectional=true
