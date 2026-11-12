#include "algorithms/test/test_pc.h"

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>


DEFINE_string(graph_name, "graph", "Logical graph name for output logs");
DEFINE_string(modes, "temporal,static", "temporal, static, or temporal,static");
DEFINE_string(query_file, "", "Timestamp: 'l r'; interval: 't', one per line");
DEFINE_string(pc_pairs_file, "", "Vertex pairs: one 'u v' per line, shared with AM-tree");
DEFINE_string(answers_prefix, "", "Write <prefix>_<model>_<mode>.txt when nonempty");
DEFINE_bool(verify_modes, true, "Assert identical static and temporal answers, if both run");
namespace {

using Window = std::pair<int32_t, int32_t>;

std::string WithoutComments(const std::string& line) {
  return line.substr(0, line.find_first_of("#%"));
}

std::vector<Window> ReadWindows(const std::string& file, bool interval) {
  if (file.empty()) {
    // Allow running one query from the project's existing ts flags.
    pc::Check(FLAGS_ts_start <= FLAGS_ts_end,
              "--ts_start must be <= --ts_end");
    pc::Check(FLAGS_ts_end <= static_cast<uint32_t>(INT32_MAX),
              "time endpoint exceeds int32_t benchmark API");
    if (interval)
      pc::Check(FLAGS_ts_start == FLAGS_ts_end,
                "interval PC requires Cover(t), i.e. ts_start == ts_end");
    return {{static_cast<int32_t>(FLAGS_ts_start),
             static_cast<int32_t>(FLAGS_ts_end)}};
  }
  std::ifstream in(file);
  pc::Check(static_cast<bool>(in), "Cannot open --query_file: " + file);
  std::vector<Window> windows;
  std::string line;
  size_t lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    std::istringstream ss(WithoutComments(line));
    int64_t a = 0, b = 0;
    if (!(ss >> a)) {
      ss.clear();
      std::string token;
      if (ss >> token)
        throw std::runtime_error("Invalid timestamp at " + file + ":" + std::to_string(lineno));
      continue;
    }
    if (!interval) {
      pc::Check(static_cast<bool>(ss >> b),
                "Expected two integers 'l r' at " + file + ":" + std::to_string(lineno));
    } else if (!(ss >> b)) {
      ss.clear();
      b = a;
    }
    std::string extra;
    pc::Check(!(ss >> extra),
              "Extra data at " + file + ":" + std::to_string(lineno));
    pc::Check(a >= 0 && b >= 0 && a <= b && b <= INT32_MAX,
              "Time out of range or invalid window at " + file + ":" + std::to_string(lineno));
    pc::Check(!interval || a == b,
              "Interval PC requires Cover(t), not Overlap(l,r), at " + file + ":" + std::to_string(lineno));
    windows.push_back({static_cast<int32_t>(a), static_cast<int32_t>(b)});
  }
  pc::Check(in.eof(), "Error reading --query_file: " + file);
  pc::Check(!windows.empty(), "Empty query file: " + file);
  return windows;
}

struct ModeSelection {
  bool temporal = false;
  bool static_graph = false;
};

ModeSelection ParseModes(const std::string& arg) {
  ModeSelection result;
  std::istringstream ss(arg);
  std::string token;
  while (std::getline(ss, token, ',')) {
    auto begin = token.find_first_not_of(" \t\r\n");
    pc::Check(begin != std::string::npos, "Empty mode in --modes");
    auto end = token.find_last_not_of(" \t\r\n");
    token = token.substr(begin, end - begin + 1);
    if (token == "temporal") {
      pc::Check(!result.temporal, "Duplicate temporal mode");
      result.temporal = true;
    } else if (token == "static") {
      pc::Check(!result.static_graph, "Duplicate static mode");
      result.static_graph = true;
    } else {
      throw std::runtime_error("Unknown mode: " + token);
    }
  }
  pc::Check(result.temporal || result.static_graph,
            "--modes must include temporal and/or static");
  return result;
}

struct Totals {
  std::vector<uint8_t> answers;
  double query_median_sum_s = 0.0;
  double query_avg_sum_s = 0.0;
  double extract_total_s = 0.0;
  size_t workers = 0;

  void Add(const pc::BatchReport& r) {
    pc::AppendAnswers(answers, r);
    query_median_sum_s += r.query_median_s;
    query_avg_sum_s += r.query_avg_s;
    if (r.extract_s >= 0) extract_total_s += r.extract_s;
    workers = r.workers;
  }
};

void PrintSummary(const char* model, const char* mode,
                  const Totals& total, size_t n_windows) {
  const bool is_static = std::string(mode) == "static";
  pc::PrintAggregate(model, mode, total.answers,
                     total.query_median_sum_s,
                     is_static ? total.extract_total_s : -1.0);
  const double n = static_cast<double>(total.answers.size());
  std::cout << std::fixed << std::setprecision(9)
            << "[query_summary] graph_name=" << FLAGS_graph_name
            << " graph_type=" << model
            << " mode=" << mode
            << " algorithm=bidirectional_bfs"
            << " workers=" << total.workers
            << " num_windows=" << n_windows
            << " num_queries=" << total.answers.size()
            << " query_median_sum_s=" << total.query_median_sum_s
            << " query_avg_sum_s=" << total.query_avg_sum_s
            << " avg_pc_query_s=" << total.query_median_sum_s / n
            << " extract_total_s=" << (is_static ? total.extract_total_s : 0.0)
            << " total_with_extract_s=" << total.query_median_sum_s +
                   (is_static ? total.extract_total_s : 0.0)
            << " connected_count=";
  size_t connected = 0;
  for (uint8_t a : total.answers) connected += (a != 0);
  std::cout << connected << " checksum=" << pc::Checksum(total.answers) << '\n';
}

void SaveAnswers(const char* model, const char* mode,
                 const Totals& total) {
  if (FLAGS_answers_prefix.empty()) return;
  const std::string filename = FLAGS_answers_prefix + "_" + model +
                               "_" + mode + ".txt";
  pc::WriteAnswers(filename, total.answers);
  std::cout << "[answers] graph_type=" << model
            << " mode=" << mode << " file=" << filename << '\n';
}

template <bool Interval, class Graph>
void RunWorkload(const Graph& G, const char* model,
                 const std::vector<Window>& windows,
                 const ModeSelection modes) {
  const auto pairs = pc::LoadPairs(FLAGS_pc_pairs_file, G.num_vertices());
  pc::Check(FLAGS_rounds > 0 && FLAGS_rounds <= static_cast<uint32_t>(INT32_MAX),
            "--rounds must be in [1,INT32_MAX]");
  pc::Check(FLAGS_warmup_rounds <= static_cast<uint32_t>(INT32_MAX),
            "--warmup_rounds exceeds INT32_MAX");
  pc::Check(windows.size() <= std::numeric_limits<size_t>::max() / pairs.size(),
            "Query count overflow");
  const pc::Options options{static_cast<int>(FLAGS_warmup_rounds),
                            static_cast<int>(FLAGS_rounds)};
  const auto total_queries = windows.size() * pairs.size();

  std::cout << "[query_info] graph_name=" << FLAGS_graph_name
            << " graph_type=" << model
            << " num_windows=" << windows.size()
            << " num_pairs=" << pairs.size()
            << " num_queries=" << total_queries
            << " query_file=" << FLAGS_query_file
            << " pc_pairs_file=" << FLAGS_pc_pairs_file
            << " modes=" << FLAGS_modes
            << " warmup=" << FLAGS_warmup_rounds
            << " rounds=" << FLAGS_rounds << '\n';

  Totals temporal, static_graph;
  temporal.answers.reserve(total_queries);
  static_graph.answers.reserve(total_queries);
  const auto whole_start = Clock::now();

  for (size_t wi = 0; wi < windows.size(); ++wi) {
    const auto [l, r] = windows[wi];
    std::cout << "[query_begin] window_id=" << wi
              << " ts_start=" << l << " ts_end=" << r
              << " num_pairs=" << pairs.size() << '\n';
    pc::BatchReport temporal_report, static_report;

    if (modes.temporal) {
      if constexpr (Interval)
        temporal_report = RunIntervalTemporalPCBenchmark(G, l, r, pairs, options);
      else
        temporal_report = RunTimestampTemporalPCBenchmark(G, l, r, pairs, options);
      temporal.Add(temporal_report);
    }
    if (modes.static_graph) {
      if constexpr (Interval)
        static_report = RunIntervalStaticPCBenchmark(G, l, r, pairs, options);
      else
        static_report = RunTimestampStaticPCBenchmark(G, l, r, pairs, options);
      static_graph.Add(static_report);
    }
    if (modes.temporal && modes.static_graph && FLAGS_verify_modes) {
      pc::CheckEqual(temporal_report.answers, static_report.answers);
      std::cout << "[pc_verify] window_id=" << wi
                << " result=PASS num_pairs=" << pairs.size() << '\n';
    }
    std::cout << "[query_end] window_id=" << wi
              << " temporal_median_s="
              << (modes.temporal ? temporal_report.query_median_s : 0.0)
              << " static_median_s="
              << (modes.static_graph ? static_report.query_median_s : 0.0)
              << " static_extract_s="
              << (modes.static_graph ? static_report.extract_s : 0.0)
              << '\n';
  }

  const double all_wall_s = SecondsSince(whole_start, Clock::now());
  if (modes.temporal) {
    PrintSummary(model, "temporal", temporal, windows.size());
    SaveAnswers(model, "temporal", temporal);
  }
  if (modes.static_graph) {
    PrintSummary(model, "static", static_graph, windows.size());
    SaveAnswers(model, "static", static_graph);
  }
  if (modes.temporal && modes.static_graph && FLAGS_verify_modes) {
    pc::CheckEqual(temporal.answers, static_graph.answers);
    std::cout << "[pc_verify_total] graph_type=" << model
              << " result=PASS num_queries=" << total_queries
              << " checksum=" << pc::Checksum(temporal.answers) << '\n';
  }
  std::cout << "[query_wall] graph_type=" << model
            << " total_wall_s=" << all_wall_s << '\n';
}

}  // namespace

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);
  try {
    const ModeSelection modes = ParseModes(FLAGS_modes);
    pc::Check(FLAGS_bidirectional,
              "PC is undirected: use --bidirectional=true");
    pc::Check(!FLAGS_pc_pairs_file.empty(), "--pc_pairs_file is required");
    pc::Check(FLAGS_graph_type == "timestamp" || FLAGS_graph_type == "interval",
              "--graph_type must be timestamp or interval");
    const bool interval = FLAGS_graph_type == "interval";
    auto windows = ReadWindows(FLAGS_query_file, interval);

    std::cout << "Loading " << FLAGS_graph_type << " graph...\n";
    const auto t0 = Clock::now();

if (interval) {
    if (FLAGS_interval_container == "interval_tree") {
        IvGraph G = LoadIntervalGraph();
        const double load_s = SecondsSince(t0, Clock::now());

        std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                  << " graph_type=interval"
                  << " container=interval_tree"
                  << " n=" << G.num_vertices()
                  << " m=" << G.num_edges()
                  << " load_s=" << load_s << '\n';

        RunWorkload<true>(G, "interval", windows, modes);

    } else if (FLAGS_interval_container == "cpam") {
        pc::Check(!modes.temporal,
                  "CPAM benchmark should use --modes=static");

        IvGraphCPAM G = LoadIntervalGraphCPAM();
        const double load_s = SecondsSince(t0, Clock::now());

        std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                  << " graph_type=interval"
                  << " container=cpam"
                  << " n=" << G.num_vertices()
                  << " m=" << G.num_edges()
                  << " load_s=" << load_s << '\n';

        RunWorkload<true>(G, "interval", windows, modes);
        std::cout.flush();
        std::cerr.flush();
        std::exit(0);

    } else {
        throw std::invalid_argument(
            "Unknown interval container: " +
            FLAGS_interval_container);
    }
}else {
      TGraph G = LoadTimestampGraph();
      const double load_s = SecondsSince(t0, Clock::now());
      std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                << " graph_type=timestamp n=" << G.num_vertices()
                << " m=" << G.num_edges()
                << " load_s=" << load_s << '\n';
      RunWorkload<false>(G, "timestamp", windows, modes);
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "[Error] " << e.what() << '\n';
    return 1;
  }
}
