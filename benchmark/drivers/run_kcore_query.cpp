// Timestamp historical fixed-k core query benchmark.
// Input: --query_file (ts_start ts_end), --k_file (one positive k per line).
// Each (window, k) pair is an independent query.
#include "algorithms/algo/bfs.h"
#include "algorithms/test/test_kcore.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

DEFINE_string(graph_name, "graph", "Logical graph name in benchmark logs.");
DEFINE_string(modes, "temporal", "Modes: temporal, static, or temporal,static.");
DEFINE_string(query_file, "", "Timestamp windows: ts_start ts_end per line.");
DEFINE_string(k_file, "", "Fixed-k queries: one positive k per line.");
DEFINE_uint32(kcore_k, 1, "Fallback k when --k_file is omitted.");
DEFINE_string(kcore_k_impl, "auto", "Fixed-k peeling: auto, sampled, or simple.");
DEFINE_uint32(kcore_k_sample_slack, 4096,
              "Minimum degree-minus-k slack before enabling hub sampling.");

namespace {

std::string RemoveComment(const std::string& line) {
    size_t at = line.find_first_of("#%");
    return line.substr(0, at);
}

std::vector<std::pair<int32_t, int32_t>> LoadQueryFile(
    const std::string& filename) {
    std::ifstream fin(filename);
    if (!fin) throw std::runtime_error("Cannot open query file: " + filename);
    std::vector<std::pair<int32_t, int32_t>> queries;
    std::string line;
    size_t line_no = 0;
    while (std::getline(fin, line)) {
        ++line_no;
        line = RemoveComment(line);
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        std::istringstream iss(line);
        int64_t left = 0, right = 0;
        std::string extra;
        if (!(iss >> left >> right) || (iss >> extra) ||
            left > right ||
            left < std::numeric_limits<int32_t>::min() ||
            right > std::numeric_limits<int32_t>::max()) {
            throw std::runtime_error("Invalid window at " + filename + ":" +
                                     std::to_string(line_no));
        }
        queries.emplace_back(static_cast<int32_t>(left),
                             static_cast<int32_t>(right));
    }
    if (!fin.eof()) throw std::runtime_error("Error reading " + filename);
    if (queries.empty()) throw std::runtime_error("Empty query file: " + filename);
    return queries;
}

std::vector<uintV> LoadKFile(const std::string& filename) {
    std::ifstream fin(filename);
    if (!fin) throw std::runtime_error("Cannot open k file: " + filename);
    std::vector<uintV> values;
    std::string line;
    size_t line_no = 0;
    while (std::getline(fin, line)) {
        ++line_no;
        line = RemoveComment(line);
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        std::istringstream iss(line);
        int64_t k = 0;
        std::string extra;
        if (!(iss >> k) || (iss >> extra) || k <= 0 ||
            static_cast<uint64_t>(k) > std::numeric_limits<uintV>::max()) {
            throw std::runtime_error("Invalid k at " + filename + ":" +
                                     std::to_string(line_no));
        }
        values.push_back(static_cast<uintV>(k));
    }
    if (!fin.eof()) throw std::runtime_error("Error reading " + filename);
    if (values.empty()) throw std::runtime_error("Empty k file: " + filename);
    return values;
}

struct ModeSelection {
    bool temporal = false;
    bool static_graph = false;
};

ModeSelection ParseModes(const std::string& modes) {
    ModeSelection selected;
    std::istringstream iss(modes);
    std::string token;
    while (std::getline(iss, token, ',')) {
        const size_t first = token.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            throw std::runtime_error("Empty mode in --modes");
        }
        const size_t last = token.find_last_not_of(" \t\r\n");
        token = token.substr(first, last - first + 1);
        if (token == "temporal") selected.temporal = true;
        else if (token == "static") selected.static_graph = true;
        else throw std::runtime_error("Unsupported mode: " + token);
    }
    if (!selected.temporal && !selected.static_graph) {
        throw std::runtime_error("--modes must include temporal and/or static");
    }
    return selected;
}

kcore_fixed_sampled::KCoreKImpl ParseImpl(const std::string& name) {
    using kcore_fixed_sampled::KCoreKImpl;
    if (name == "auto") return KCoreKImpl::kAuto;
    if (name == "sampled") return KCoreKImpl::kSampled;
    if (name == "simple") return KCoreKImpl::kSimple;
    throw std::runtime_error("Invalid --kcore_k_impl: " + name);
}

} // namespace

int main(int argc, char** argv) {
    gflags::ParseCommandLineFlags(&argc, &argv, true);
    try {
        const auto modes = ParseModes(FLAGS_modes);
        const auto impl = ParseImpl(FLAGS_kcore_k_impl);
        if (FLAGS_rounds == 0) {
            throw std::runtime_error("--rounds must be at least 1");
        }
        if (!FLAGS_bidirectional) {
            throw std::runtime_error(
                "Historical k-core requires an undirected graph: "
                "run with --bidirectional=true");
        }

        std::vector<std::pair<int32_t, int32_t>> windows;
        if (!FLAGS_query_file.empty()) {
            windows = LoadQueryFile(FLAGS_query_file);
        } else {
            if (FLAGS_ts_start > FLAGS_ts_end) {
                throw std::runtime_error("ts_start must be <= ts_end");
            }
            windows.emplace_back(FLAGS_ts_start, FLAGS_ts_end);
        }
        std::vector<uintV> ks;
        if (!FLAGS_k_file.empty()) ks = LoadKFile(FLAGS_k_file);
        else {
            if (FLAGS_kcore_k == 0)
                throw std::runtime_error("--kcore_k must be positive");
            ks.push_back(static_cast<uintV>(FLAGS_kcore_k));
        }

        std::cout << "\nLoading timestamp graph...\n";
        auto load_start = Clock::now();
        TGraph G = LoadTimestampGraph();
        auto load_end = Clock::now();
        const double graph_load_s = SecondsSince(load_start, load_end);

        std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
                  << " graph_type=timestamp"
                  << " n=" << G.num_vertices()
                  << " m=" << G.num_edges()
                  << " load_s=" << graph_load_s << "\n";
        std::cout << "[query_info] num_windows=" << windows.size()
                  << " num_k=" << ks.size()
                  << " num_queries=" << windows.size() * ks.size()
                  << " query_file=" << FLAGS_query_file
                  << " k_file=" << FLAGS_k_file
                  << " modes=" << FLAGS_modes
                  << " impl=" << FLAGS_kcore_k_impl
                  << " sample_slack=" << FLAGS_kcore_k_sample_slack
                  << " rounds=" << FLAGS_rounds << "\n";

        // Summed average *measured* cost per (window,k) query. For the static
        // path, each independent query also pays its own snapshot extraction.
        double temporal_query_s = 0.0;
        double static_algorithm_s = 0.0;
        double static_extract_s = 0.0;
        size_t qid = 0;
        auto all_start = Clock::now();

        for (size_t wi = 0; wi < windows.size(); ++wi) {
            const auto [ts_start, ts_end] = windows[wi];
            for (size_t ki = 0; ki < ks.size(); ++ki) {
                const uintV k = ks[ki];
                std::cout << "\n[query_begin] qid=" << qid
                          << " window_id=" << wi
                          << " k_id=" << ki
                          << " ts_start=" << ts_start
                          << " ts_end=" << ts_end
                          << " k=" << k << "\n";

                auto query_start = Clock::now();
                double temporal_avg_s = 0.0;
                double static_avg_s = 0.0;
                double extract_s = 0.0;

                if (modes.static_graph) {
                    TimestampKCoreKTiming stats;
                    RunTimestampStaticKCoreKBenchmark(
                        G, ts_start, ts_end, k, impl,
                        static_cast<uintV>(FLAGS_kcore_k_sample_slack), &stats);
                    static_avg_s = stats.avg_algorithm_s;
                    extract_s = stats.extract_s;
                    static_algorithm_s += static_avg_s;
                    static_extract_s += extract_s;
                }
                if (modes.temporal) {
                    TimestampKCoreKTiming stats;
                    RunTimestampTemporalKCoreKBenchmark(
                        G, ts_start, ts_end, k, impl,
                        static_cast<uintV>(FLAGS_kcore_k_sample_slack), &stats);
                    temporal_avg_s = stats.avg_algorithm_s;
                    temporal_query_s += temporal_avg_s;
                }

                auto query_end = Clock::now();
                std::cout << "[query_end] qid=" << qid
                          << " k=" << k
                          << " temporal_avg_s=" << temporal_avg_s
                          << " static_avg_s=" << static_avg_s
                          << " extract_s=" << extract_s
                          << " wall_s=" << SecondsSince(query_start, query_end)
                          << "\n";
                ++qid;
            }
        }
        auto all_end = Clock::now();
        const double all_wall_s = SecondsSince(all_start, all_end);
        const double static_total_s = static_algorithm_s + static_extract_s;

        std::cout << "\n[preprocess_summary] graph_load_s=" << graph_load_s
                  << "\n";
        std::cout << "[query_summary] graph_name=" << FLAGS_graph_name
                  << " num_windows=" << windows.size()
                  << " num_k=" << ks.size()
                  << " num_queries=" << qid
                  << " temporal_total_query_s=" << temporal_query_s
                  << " temporal_avg_query_s=" << (temporal_query_s / qid)
                  << " static_algorithm_total_s=" << static_algorithm_s
                  << " static_extract_total_s=" << static_extract_s
                  << " static_total_query_s=" << static_total_s
                  << " static_avg_query_s=" << (static_total_s / qid)
                  << " total_wall_s=" << all_wall_s
                  << " avg_wall_s=" << (all_wall_s / qid)
                  << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "[Error] " << e.what() << "\n";
        return 1;
    }
}
