// One process == one graph load. Loops over (window, K, mode) configs
// and runs fixed-K historical k-core queries against the same in-memory graph.
//
// This is deliberately separate from full k-core decomposition benchmarks:
//   query = ([ts_start, ts_end], K) -> K-core
// and calls TemporalKCoreFixedSelect / StaticKCoreFixedSelect.
//
// Expected runner functions are appended to algorithms/test/test_kcore.h
// (see kcore_k_runner_patch.h).

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "algorithms/test/test_kcore.h"

DEFINE_string(graph_name, "graph",
              "logical graph name printed in section markers");
DEFINE_string(modes, "temporal,static",
              "comma-separated modes: temporal,static");
DEFINE_string(window_labels, "",
              "comma-separated labels parallel to --ts_start_seq; if empty, "
              "labels are auto-generated as win<i>");

DEFINE_string(kcore_k_seq, "10",
              "comma-separated fixed K values, e.g. 10,20,50");
DEFINE_string(kcore_k_impl, "auto",
              "fixed-K implementation: auto, sampled, or simple");
DEFINE_uint32(kcore_k_sample_slack, 64,
              "minimum deg-K slack for enabling hub sampling; must be >= 1");

static std::vector<std::string> SplitCsv(const std::string& s) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string tok;
  while (std::getline(ss, tok, ',')) {
    if (!tok.empty()) out.push_back(tok);
  }
  return out;
}

static bool ParseKValues(const std::string& s, std::vector<uintV>* out) {
  out->clear();
  for (const auto& tok : SplitCsv(s)) {
    try {
      size_t pos = 0;
      unsigned long v = std::stoul(tok, &pos);
      if (pos != tok.size() || v == 0) return false;
      out->push_back((uintV)v);
    } catch (...) {
      return false;
    }
  }
  return !out->empty();
}

static bool ParseImpl(
    const std::string& s,
    kcore_fixed_sampled::KCoreKImpl* impl) {
  using kcore_fixed_sampled::KCoreKImpl;
  if (s == "auto") {
    *impl = KCoreKImpl::kAuto;
    return true;
  }
  if (s == "sampled") {
    *impl = KCoreKImpl::kSampled;
    return true;
  }
  if (s == "simple") {
    *impl = KCoreKImpl::kSimple;
    return true;
  }
  return false;
}

static bool IsSupportedMode(const std::string& mode) {
  return mode == "temporal" || mode == "static";
}

static void RunTimestampSection(
    const TGraph& G, const std::string& mode,
    int32_t s, int32_t e, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack) {
  if (mode == "temporal") {
    RunTimestampTemporalKCoreKBenchmark(
        G, s, e, K, impl, min_slack);
  } else if (mode == "static") {
    RunTimestampStaticKCoreKBenchmark(
        G, s, e, K, impl, min_slack);
  }
}

static void RunIntervalSection(
    const IvGraph& G, const std::string& mode,
    int32_t s, int32_t e, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack) {
  if (mode == "temporal") {
    RunIntervalTemporalKCoreKBenchmark(
        G, s, e, K, impl, min_slack);
  } else if (mode == "static") {
    RunIntervalStaticKCoreKBenchmark(
        G, s, e, K, impl, min_slack);
  }
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  if (FLAGS_graph_type != "timestamp" &&
      FLAGS_graph_type != "interval" &&
      FLAGS_graph_type != "both") {
    std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
              << " (use timestamp, interval, or both)\n";
    return 1;
  }

  auto modes = SplitCsv(FLAGS_modes);
  if (modes.empty()) {
    std::cerr << "Error: --modes is empty\n";
    return 1;
  }
  for (const auto& mode : modes) {
    if (!IsSupportedMode(mode)) {
      std::cerr << "Error: unsupported mode '" << mode
                << "' (use temporal and/or static)\n";
      return 1;
    }
  }

  std::vector<uintV> k_values;
  if (!ParseKValues(FLAGS_kcore_k_seq, &k_values)) {
    std::cerr << "Error: --kcore_k_seq must be a non-empty comma-separated "
                 "list of positive integers\n";
    return 1;
  }

  if (FLAGS_kcore_k_sample_slack == 0) {
    std::cerr << "Error: --kcore_k_sample_slack must be >= 1\n";
    return 1;
  }

  kcore_fixed_sampled::KCoreKImpl impl;
  if (!ParseImpl(FLAGS_kcore_k_impl, &impl)) {
    std::cerr << "Error: unknown --kcore_k_impl=" << FLAGS_kcore_k_impl
              << " (use auto, sampled, or simple)\n";
    return 1;
  }

  auto windows = GetTimeWindowsFromFlags();
  if (windows.empty()) {
    std::cerr << "Error: no time windows were derived from "
                 "--ts_start_seq/--ts_end_seq\n";
    return 1;
  }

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

  auto run_timestamp_block = [&](const TGraph& G) {
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& tw = windows[i];
      const std::string& wl = labels[i];

      for (uintV K : k_values) {
        for (const auto& mode : modes) {
          std::cout << "[bench_section_begin]"
                    << " section_id=" << section_id
                    << " graph=" << FLAGS_graph_name
                    << " graph_type=timestamp"
                    << " algo=kcore_k"
                    << " mode=" << mode
                    << " window_label=" << wl
                    << " ts_start=" << tw.start
                    << " ts_end=" << tw.end
                    << " k=" << K
                    << " impl=" << KCoreKImplName(impl)
                    << " sample_slack=" << FLAGS_kcore_k_sample_slack
                    << "\n"
                    << std::flush;

          RunTimestampSection(
              G, mode, (int32_t)tw.start, (int32_t)tw.end, K, impl,
              (uintV)FLAGS_kcore_k_sample_slack);

          std::cout << "[bench_section_end]"
                    << " section_id=" << section_id << "\n"
                    << std::flush;
          ++section_id;
        }
      }
    }
  };

  auto run_interval_block = [&](const IvGraph& G) {
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& tw = windows[i];
      const std::string& wl = labels[i];

      for (uintV K : k_values) {
        for (const auto& mode : modes) {
          std::cout << "[bench_section_begin]"
                    << " section_id=" << section_id
                    << " graph=" << FLAGS_graph_name
                    << " graph_type=interval"
                    << " algo=kcore_k"
                    << " mode=" << mode
                    << " window_label=" << wl
                    << " ts_start=" << tw.start
                    << " ts_end=" << tw.end
                    << " k=" << K
                    << " impl=" << KCoreKImplName(impl)
                    << " sample_slack=" << FLAGS_kcore_k_sample_slack
                    << "\n"
                    << std::flush;

          RunIntervalSection(
              G, mode, (int32_t)tw.start, (int32_t)tw.end, K, impl,
              (uintV)FLAGS_kcore_k_sample_slack);

          std::cout << "[bench_section_end]"
                    << " section_id=" << section_id << "\n"
                    << std::flush;
          ++section_id;
        }
      }
    }
  };

  if (FLAGS_graph_type == "timestamp" ||
      FLAGS_graph_type == "both") {
    std::cout << "\nLoading timestamp graph..." << std::endl;
    auto t0 = Clock::now();
    TGraph G = LoadTimestampGraph();
    auto t1 = Clock::now();

    std::cout << "[graph_info]"
              << " graph_name=" << FLAGS_graph_name
              << " graph_type=timestamp"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1)
              << "\n";

    run_timestamp_block(G);
  }

  if (FLAGS_graph_type == "interval" ||
      FLAGS_graph_type == "both") {
    std::cout << "\nLoading interval graph..." << std::endl;
    auto t0 = Clock::now();
    IvGraph G = LoadIntervalGraph();
    auto t1 = Clock::now();

    std::cout << "[graph_info]"
              << " graph_name=" << FLAGS_graph_name
              << " graph_type=interval"
              << " n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t0, t1)
              << "\n";

    run_interval_block(G);
  }

  return 0;
}

/*Example:

 ./run_kcore_query \
   --graph_type=timestamp \
   --graph_name=stackoverflow \
   --input=/data/phwang/dataset/sx-stackoverflow.txt \
   --format=txt \
   --ts_start_seq=1445288153  \
   --ts_end_seq=1457273439 \
   --window_labels=winA \
   --kcore_k_seq=10,20,50 \
   --kcore_k_impl=auto \
   --kcore_k_sample_slack=64 \
   --modes=temporal,static \
   --rounds=3 \
   --warmup_rounds=1 \
   --bidirectional=true

*/