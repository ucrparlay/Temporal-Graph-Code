#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algorithms/algo/bfs.h"
#include "algorithms/bench_common.h"
#include "algorithms/TemporalDistances.h"

DEFINE_string(graph_name, "graph",
              "Logical graph name used in logs.");

DEFINE_string(sources_file, "",
              "One original vertex ID per line.");

DEFINE_bool(tglib_check, false,
            "Compare TGLib against our EA.");

DEFINE_int32(tglib_check_sources, 2,
             "Number of sources to verify (0 = all).");

DEFINE_int64(ea_start_time, 0,
             "Fixed starting time.");

#include "algorithms/test/test_bfs.h"
#include "baselines/kairos/load_source.h"
#include "algorithms/algo/earliest_arrival.h"

using TGLibGraph =
    tglib::OrderedEdgeList<tglib::TemporalEdge>;

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  try {
    if (FLAGS_ea_start_time != 0) {
      throw std::invalid_argument(
          "TGLib source-only parity requires "
          "--ea_start_time=0");
    }

    const tglib::TimeInterval interval{
        0, tglib::inf
    };

    std::unique_ptr<TGLibGraph> tg;
    std::vector<uintV> sources;

    size_t n = 0;
    size_t m = 0;

    double load_s = 0.0;
    double extract_s = 0.0;
    double preprocessing_s = 0.0;

    constexpr uint64_t index_memory_bytes = 0;

    {
      const auto load_start = Clock::now();

      TGraph G = LoadTimestampGraph();

      load_s = SecondsSince(
          load_start, Clock::now());

      n = G.num_vertices();
      m = G.num_edges();

      if (n == 0 ||
          n > static_cast<size_t>(
              std::numeric_limits<
                  tglib::NodeId>::max())) {
        throw std::runtime_error(
            "Graph size outside TGLib NodeId range");
      }

      sources = FLAGS_sources_file.empty()
          ? PickSources(
                G.num_vertices(),
                FLAGS_num_sources,
                FLAGS_source_seed)
          : LoadSourcesFromFile(
                FLAGS_sources_file,
                FLAGS_num_sources);

      if (sources.empty()) {
        throw std::runtime_error(
            "No sources selected");
      }

      for (uintV source : sources) {
        if (source >= n) {
          throw std::runtime_error(
              "Source ID out of range");
        }
      }

      std::cout
          << "[graph_info]"
          << " graph_name=" << FLAGS_graph_name
          << " graph_type=timestamp"
          << " n=" << n
          << " m=" << m
          << " load_s=" << load_s
          << " bidirectional="
          << (FLAGS_bidirectional ? "true" : "false")
          << '\n';

      {
        const auto extract_start = Clock::now();

        std::vector<tglib::TemporalEdge> edge_list;
        edge_list.reserve(m);

        const std::vector<TGraph::Predicate>
            no_predicates;

        tglib::Time min_time = tglib::inf;
        tglib::Time max_time = 0;

        for (size_t u = 0; u < n; ++u) {
          G.for_each_edge(
              static_cast<uintV>(u),
              no_predicates,
              [&](const TGraph::Edge& e) {
                if (e.v >= n) {
                  throw std::runtime_error(
                      "Edge endpoint out of range");
                }

                const auto t =
                    static_cast<tglib::Time>(
                        e.temporal_info);

                if (t >= tglib::inf - 1) {
                  throw std::runtime_error(
                      "Timestamp outside TGLib range");
                }

                edge_list.push_back({
                    static_cast<tglib::NodeId>(u),
                    static_cast<tglib::NodeId>(e.v),
                    t,
                    1
                });

                min_time = std::min(min_time, t);
                max_time = std::max(max_time, t + 1);
              });
        }

        if (edge_list.size() != m) {
          throw std::runtime_error(
              "Converted edge count does not match CSR");
        }

        if (edge_list.empty()) {
          min_time = 0;
          max_time = 0;
        }

        extract_s = SecondsSince(
            extract_start, Clock::now());

        const auto preprocessing_start = Clock::now();

        // OrderedEdgeList requires globally sorted edges.
        // Sorting is included in preprocessing time.
        std::sort(edge_list.begin(), edge_list.end());

        const tglib::TimeInterval graph_interval{
            min_time, max_time
        };

        tg = std::make_unique<TGLibGraph>(
            static_cast<tglib::NodeId>(n),
            std::move(edge_list),
            graph_interval);

        preprocessing_s = SecondsSince(
            preprocessing_start, Clock::now());
      }

      if (static_cast<size_t>(
              tg->getNumberOfNodes()) != n ||
          static_cast<size_t>(
              tg->getNumberOfEdges()) != m) {
        throw std::runtime_error(
            "TGLib graph size mismatch");
      }

      // Base graph memory, not auxiliary index memory.
      const uint64_t edge_memory_bytes =
          static_cast<uint64_t>(m) *
          sizeof(tglib::TemporalEdge);

      // OrderedEdgeList does not store a TGNode array.
      constexpr uint64_t vertex_memory_bytes = 0;

      const uint64_t graph_memory_est_bytes =
          edge_memory_bytes +
          vertex_memory_bytes;

      constexpr double GB =  1024.0 * 1024.0 * 1024.0;

      std::cout
          << std::fixed
          << std::setprecision(9)
          << "[tglib_ea_preprocessing]"
          << " graph_name=" << FLAGS_graph_name
          << " container=ordered_edge_list"
          << " n=" << n
          << " m=" << m
          << " load_s=" << load_s
          << " extract_s=" << extract_s
          << " preprocessing_s=" << preprocessing_s
          << " transition_time=1"
          << '\n';

      std::cout
          << "[tglib_ea_memory]"
          << " graph_name=" << FLAGS_graph_name
          << " n=" << n
          << " m=" << m
          << " edge_size_bytes="
          << sizeof(tglib::TemporalEdge)
          << " vertex_size_bytes=0"
          << " edge_memory_bytes="
          << edge_memory_bytes
          << " vertex_memory_bytes="
          << vertex_memory_bytes
          << " graph_memory_est_bytes="
          << graph_memory_est_bytes
          << " graph_memory_est_gb="
          << graph_memory_est_bytes / GB
          << " index_memory_bytes="
          << index_memory_bytes
          << " index_memory_gb="
          << index_memory_bytes / GB
          << '\n';

      if (FLAGS_tglib_check) {
        size_t checks = sources.size();

        if (FLAGS_tglib_check_sources > 0) {
          checks = std::min(
              checks,
              static_cast<size_t>(
                  FLAGS_tglib_check_sources));
        }

        for (size_t i = 0; i < checks; ++i) {
          std::vector<int64_t> ours;

          TemporalEarliestArrival(
              sources[i], G, 0, &ours);

          const auto theirs =
              tglib::earliest_arrival_times(
                  *tg,
                  static_cast<tglib::NodeId>(
                      sources[i]),
                  interval);

          if (ours.size() != theirs.size()) {
            throw std::runtime_error(
                "EA comparison length mismatch");
          }

          for (size_t v = 0; v < ours.size(); ++v) {
            if (ours[v] != theirs[v]) {
              throw std::runtime_error(
                  "EA mismatch source=" +
                  std::to_string(sources[i]) +
                  " vertex=" +
                  std::to_string(v) +
                  " ours=" +
                  std::to_string(ours[v]) +
                  " tglib=" +
                  std::to_string(theirs[v]));
            }
          }

          std::cout
              << "[tglib_ea]"
              << " check_source=" << sources[i]
              << " result=pass"
              << '\n';
        }
      }

    } 

    std::cout
        << "[tglib_ea]"
        << " graph_type=timestamp"
        << " num_sources=" << sources.size()
        << " source_seed=" << FLAGS_source_seed
        << " sources_file=" << FLAGS_sources_file
        << " top_sources=" << FLAGS_top_sources
        << " start_time=0"
        << " end_time=unbounded"
        << " warmup=" << FLAGS_warmup_rounds
        << " rounds=" << FLAGS_rounds
        << " mode=tglib_ordered_edge_list"
        << " transition_time=1"
        << '\n';

    auto results = RunBfsAcrossSources(
        "[tglib_ea]",
        sources,
        [&](uintV s) -> size_t {
          const auto arrival =
              tglib::earliest_arrival_times(
                  *tg,
                  static_cast<tglib::NodeId>(s),
                  interval);

          return static_cast<size_t>(
              std::count_if(
                  arrival.begin(),
                  arrival.end(),
                  [](tglib::Time t) {
                    return t != tglib::inf;
                  }));
        });

    ReportTopKBfs(
        "[tglib_ea]",
        results,
        FLAGS_top_sources);

    return EXIT_SUCCESS;

  } catch (const std::exception& e) {
    std::cerr
        << "[tglib_ea] ERROR: "
        << e.what()
        << '\n';

    return EXIT_FAILURE;
  }
}