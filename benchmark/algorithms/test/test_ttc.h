#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algorithms/algo/ttc.h"

namespace temporal_ttc_test_detail {

using Clock = std::chrono::steady_clock;

inline double ElapsedSeconds(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

inline uint64_t ParseCount(const std::string& token) {
    if (token.empty() ||
        !std::all_of(token.begin(), token.end(),
                     [](char c) { return c >= '0' && c <= '9'; })) {
        throw std::runtime_error("Invalid non-negative integer: " + token);
    }
    size_t pos = 0;
    const auto value = std::stoull(token, &pos);
    if (pos != token.size())
        throw std::runtime_error("Invalid non-negative integer: " + token);
    if (value > std::numeric_limits<uint64_t>::max())
        throw std::overflow_error("Integer exceeds uint64_t: " + token);
    return static_cast<uint64_t>(value);
}

inline void CheckCounts(const TemporalTriangleCounts& actual,
                        const TemporalTriangleCounts& expected,
                        int64_t delta, const std::string& ref,
                        bool check_static = true) {
    if (check_static && actual.static_triangles != expected.static_triangles) {
        throw std::runtime_error(
            "TTC static triangle mismatch reference=" + ref +
            " delta=" + std::to_string(delta) +
            " actual=" + std::to_string(actual.static_triangles) +
            " expected=" + std::to_string(expected.static_triangles));
    }

    for (size_t i = 0; i < actual.motif_counts.size(); ++i) {
        if (actual.motif_counts[i] != expected.motif_counts[i]) {
            throw std::runtime_error(
                "TTC motif mismatch reference=" + ref +
                " delta=" + std::to_string(delta) +
                " motif=M" + std::to_string(i + 1) +
                " actual=" + std::to_string(actual.motif_counts[i]) +
                " expected=" + std::to_string(expected.motif_counts[i]));
        }
    }
}

inline void WriteMotifCounts(const TemporalTriangleCounts& result,
                             const std::string& path) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("Cannot open TTC output: " + path);

    // ETTC-compatible format: exactly M1..M8, one count per line.
    for (uint64_t x : result.motif_counts) out << x << '\n';
    out.close();
    if (!out) throw std::runtime_error("Failed to write TTC output: " + path);
}

inline TemporalTriangleCounts ReadETTCCounts(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot open ETTC result: " + path);

    TemporalTriangleCounts result;
    std::string token;

    for (auto& x : result.motif_counts) {
        if (!(in >> token))
            throw std::runtime_error("Expected 8 ETTC counts: " + path);
        x = ParseCount(token);
    }

    if (in >> token || !in.eof())
        throw std::runtime_error("Unexpected extra ETTC result data: " + path);
    return result;
}

// The reference classifies motifs by canonically renaming the first
// chronological edge's source to 0, its destination to 1, and the remaining
// vertex to 2. It does not use the optimized kernel's orientation table.
struct ReferenceEdge {
    uintV src, dst;
    Timestamp t;
};

inline size_t ReferenceMotif(const ReferenceEdge& a,
                             const ReferenceEdge& b,
                             const ReferenceEdge& c) {
    auto label = [&](uintV u) {
        return u == a.src ? 0 : u == a.dst ? 1 : 2;
    };

    const int second = 10 * label(b.src) + label(b.dst);
    const int third = 10 * label(c.src) + label(c.dst);

    if (second == 21 && third == 2)  return 0;  // M1
    if (second == 21 && third == 20) return 1;  // M2
    if (second == 12 && third == 2)  return 2;  // M3
    if (second == 12 && third == 20) return 3;  // M4
    if (second == 2 && third == 21)  return 4;  // M5
    if (second == 20 && third == 21) return 5;  // M6
    if (second == 2 && third == 12)  return 6;  // M7
    if (second == 20 && third == 12) return 7;  // M8

    throw std::logic_error("Invalid reference triangle motif");
}

}  // namespace temporal_ttc_test_detail

// Reads a one-column delta file, such as ttc_query.txt.
// Supports the current single-query workload and multiple queries.
inline std::vector<int64_t> LoadTemporalTriangleQueries(
        const std::string& query_file) {
    std::ifstream in(query_file);
    if (!in)
        throw std::runtime_error("Cannot open TTC query file: " + query_file);

    std::vector<int64_t> deltas;
    std::string token;

    while (in >> token) {
        const uint64_t value =
            temporal_ttc_test_detail::ParseCount(token);

        if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            throw std::overflow_error("TTC delta exceeds int64_t");

        deltas.push_back(static_cast<int64_t>(value));
    }

    if (!in.eof() || deltas.empty())
        throw std::runtime_error("Invalid TTC query file: " + query_file);

    return deltas;
}

// Fixed delta queries on one directed timestamp graph.
// The driver must load the graph with bidirectional=false.
//
// graph_preprocessing_s and graph_index_memory_bytes are optional:
// pass the TS-CSR build time / extra index memory if these are not already
// reported separately by the driver. Do not include raw graph bytes or I/O.
//
// Uses the same FLAGS_warmup_rounds and FLAGS_rounds as existing benchmarks.
// Returns the eight counts of each query from the first measured round.
template <class Graph>
std::vector<TemporalTriangleCounts>
RunTimestampTemporalTriangleCountingBenchmark(
        const Graph& G,
        const std::vector<int64_t>& deltas,
        const std::string& output_prefix = "",
        double graph_preprocessing_s = 0.0,
        uint64_t graph_index_memory_bytes = 0) {
    using namespace temporal_ttc_test_detail;

    const int warmup = FLAGS_warmup_rounds;
    const int rounds = FLAGS_rounds;

    if (deltas.empty() || warmup < 0 || rounds <= 0 ||
        graph_preprocessing_s < 0) {
        throw std::runtime_error("Invalid TTC benchmark settings");
    }

    for (int64_t delta : deltas) {
        if (delta < 0) throw std::runtime_error("Negative TTC delta");
    }

    std::cout << std::fixed << std::setprecision(9);
    std::cout << "[temporal_ttc] graph_type=timestamp"
              << " num_queries=" << deltas.size()
              << " warmup=" << warmup
              << " rounds=" << rounds
              << " edge_semantics=directed"
              << " mode=degree_oriented_sliding_window"
              << std::endl;

    // Build the TTC-specific index once and reuse it for all deltas.
    const auto build_start = Clock::now();
    TemporalTriangleIndex index(G);
    const double ttc_preprocessing_s = ElapsedSeconds(build_start);

    const double preprocessing_s =
        graph_preprocessing_s + ttc_preprocessing_s;

    const uint64_t ttc_index_bytes = index.index_memory_bytes();
    if (ttc_index_bytes >
        std::numeric_limits<uint64_t>::max() - graph_index_memory_bytes)
        throw std::overflow_error("TTC index memory exceeds uint64_t");

    const uint64_t index_memory_bytes =
        graph_index_memory_bytes + ttc_index_bytes;

    std::cout << "[temporal_ttc_preprocessing]"
              << " n=" << G.num_vertices()
              << " m=" << index.num_temporal_edges()
              << " graph_preprocessing_s=" << graph_preprocessing_s
              << " ttc_preprocessing_s=" << ttc_preprocessing_s
              << " preprocessing_s=" << preprocessing_s
              << std::endl;

    std::cout << "[temporal_ttc_memory]"
              << " graph_index_memory_bytes=" << graph_index_memory_bytes
              << " ttc_index_memory_bytes=" << ttc_index_bytes
              << " index_memory_bytes=" << index_memory_bytes
              << " index_memory_gb=" << index_memory_bytes / 1e9
              << std::endl;

    std::cout << "[temporal_ttc_info]"
              << " static_edges=" << index.num_static_edges()
              << std::endl;

    std::vector<TemporalTriangleCounts> results(deltas.size());
    double measured_total_s = 0.0;

    for (int r = -warmup; r < rounds; ++r) {
        double round_s = 0.0;

        for (size_t q = 0; q < deltas.size(); ++q) {
            const int64_t delta = deltas[q];

            std::cout << "[temporal_ttc_query_start]"
                      << " round=" << r
                      << " query=" << q
                      << " delta=" << delta
                      << std::endl;

            const auto query_start = Clock::now();
            const auto result = index.Count(delta);
            const double query_s = ElapsedSeconds(query_start);

            round_s += query_s;

            // Checks, total computation, logs and output are not timed.
            if (r == 0) {
                results[q] = result;
                if (!output_prefix.empty()) {
                    WriteMotifCounts(result,
                        output_prefix + "_" + std::to_string(q) + ".txt");
                }
            } else if (r > 0) {
                CheckCounts(result, results[q], delta,
                            "first_measured_round");
            }

            std::cout << "[temporal_ttc_query]"
                      << " round=" << r
                      << " query=" << q
                      << " delta=" << delta
                      << " time_s=" << query_s
                      << " static_triangles=" << result.static_triangles
                      << " temporal_triangles=" << result.total()
                      << std::endl;
        }

        if (r >= 0) measured_total_s += round_s;

        std::cout << "[temporal_ttc_round]"
                  << " round=" << r
                  << " total_s=" << round_s
                  << std::endl;
    }

    std::cout << "[total] ttc_s=" << measured_total_s / rounds
              << std::endl;
    std::cout << "[total] queries=" << deltas.size() << std::endl;

    return results;
}

// Convenience overload for the current one-delta experiment.
template <class Graph>
std::vector<TemporalTriangleCounts>
RunTimestampTemporalTriangleCountingBenchmark(
        const Graph& G,
        int64_t delta,
        const std::string& output_prefix = "",
        double graph_preprocessing_s = 0.0,
        uint64_t graph_index_memory_bytes = 0) {
    return RunTimestampTemporalTriangleCountingBenchmark(
        G, std::vector<int64_t>{delta}, output_prefix,
        graph_preprocessing_s, graph_index_memory_bytes);
}

// Independent serial brute-force reference for small graphs only.
// Enumerates each vertex triple, each combination of directed temporal
// edges, and all six non-strict chronological orders. For simultaneous
// directed cycles, ETTC's convention counts one M4 and one M8.
template <class Graph>
TemporalTriangleCounts TemporalTriangleCountingReference(
        const Graph& G,
        int64_t delta,
        size_t max_vertices = 256,
        uint64_t max_temporal_triples = 10000000) {
    using namespace temporal_ttc_test_detail;

    if (delta < 0) throw std::runtime_error("Negative TTC delta");

    const size_t n = static_cast<size_t>(G.num_vertices());

    if (n > max_vertices)
        throw std::runtime_error(
            "Brute-force TTC is for small graphs only; use ETTC counts "
            "to check large datasets");

    using Key = std::pair<uintV, uintV>;
    std::map<Key, std::vector<ReferenceEdge>> pairs;

    for (size_t i = 0; i < n; ++i) {
        const uintV u = static_cast<uintV>(i);
        for (const auto& e : G.get_edges(u)) {
            if (e.v >= n) throw std::runtime_error("Invalid reference vertex");
            if (e.v == u) continue;
            const uintV v = e.v;
            pairs[{std::min(u, v), std::max(u, v)}].push_back(
                {u, v, e.temporal_info});
        }
    }

    TemporalTriangleCounts result;
    unsigned __int128 triples_scanned = 0;

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            const uintV u = static_cast<uintV>(i);
            const uintV v = static_cast<uintV>(j);

            const auto uv = pairs.find({u, v});
            if (uv == pairs.end()) continue;

            for (size_t k = j + 1; k < n; ++k) {
                const uintV w = static_cast<uintV>(k);
                const auto uw = pairs.find({u, w});
                const auto vw = pairs.find({v, w});
                if (uw == pairs.end() || vw == pairs.end()) continue;

                ++result.static_triangles;

                // Prevent accidentally attempting enormous brute-force work.
                triples_scanned +=
                    static_cast<unsigned __int128>(uv->second.size()) *
                    uw->second.size() * vw->second.size();

                if (triples_scanned > max_temporal_triples)
                    throw std::runtime_error("TTC reference work limit exceeded");

                for (const auto& a : uv->second) {
                    for (const auto& b : uw->second) {
                        for (const auto& c : vw->second) {
                            const auto t_min = std::min(a.t, std::min(b.t, c.t));
                            const auto t_max = std::max(a.t, std::max(b.t, c.t));

                            if (static_cast<__int128>(t_max) -
                                static_cast<__int128>(t_min) > delta)
                                continue;

                            const bool cycle =
                                a.src != b.src && a.src != c.src && b.src != c.src;
                            if (cycle && t_min == t_max) {
                                ++result.motif_counts[3];  // M4
                                ++result.motif_counts[7];  // M8
                                continue;
                            }

                            const ReferenceEdge events[3] = {a, b, c};
                            int order[3] = {0, 1, 2};

                            do {
                                const auto& x = events[order[0]];
                                const auto& y = events[order[1]];
                                const auto& z = events[order[2]];

                                if (x.t <= y.t && y.t <= z.t)
                                    ++result.motif_counts[ReferenceMotif(x, y, z)];

                            } while (std::next_permutation(
                                order, order + 3));
                        }
                    }
                }
            }
        }
    }

    return result;
}

// Small-graph correctness check. Reuses the same optimized index across
// delta queries; the independent reference only reads raw G.get_edges().
template <class Graph>
void CheckTemporalTriangleCountingAgainstReference(
        const Graph& G, const std::vector<int64_t>& deltas) {
    if (deltas.empty()) throw std::runtime_error("Empty TTC check queries");

    // Check the vertex limit before constructing a large index.
    if (static_cast<size_t>(G.num_vertices()) > 256)
        throw std::runtime_error("TTC reference check is limited to 256 vertices");

    TemporalTriangleIndex index(G);

    for (int64_t delta : deltas) {
        const auto expected = TemporalTriangleCountingReference(G, delta);
        const auto actual = index.Count(delta);
        temporal_ttc_test_detail::CheckCounts(
            actual, expected, delta, "brute_force");

        std::cout << "[temporal_ttc_check]"
                  << " reference=brute_force"
                  << " delta=" << delta
                  << " static_triangles=" << actual.static_triangles
                  << " temporal_triangles=" << actual.total()
                  << " motifs=8 status=PASS"
                  << std::endl;
    }
}

template <class Graph>
void CheckTemporalTriangleCountingAgainstReference(
        const Graph& G, int64_t delta) {
    CheckTemporalTriangleCountingAgainstReference(G, std::vector<int64_t>{delta});
}

// Large-graph correctness check from the already measured results.
// Consumes ETTC files <ettc_prefix>_0.txt, <ettc_prefix>_1.txt, ... in the
// SAME query order. Does not run TTC again. ETTC files contain motifs only.
inline void CheckTemporalTriangleCountingAgainstETTC(
        const std::vector<TemporalTriangleCounts>& actual,
        const std::vector<int64_t>& deltas,
        const std::string& ettc_prefix) {
    using namespace temporal_ttc_test_detail;
    if (actual.size() != deltas.size() || actual.empty() || ettc_prefix.empty())
        throw std::runtime_error("Invalid ETTC check inputs");

    for (size_t q = 0; q < actual.size(); ++q) {
        const std::string path = ettc_prefix + "_" + std::to_string(q) + ".txt";
        const auto expected = ReadETTCCounts(path);

        CheckCounts(actual[q], expected, deltas[q], path, false);

        std::cout << "[temporal_ttc_check]"
                  << " reference=ettc"
                  << " query=" << q
                  << " delta=" << deltas[q]
                  << " temporal_triangles=" << actual[q].total()
                  << " motifs=8 status=PASS"
                  << std::endl;
    }
}
