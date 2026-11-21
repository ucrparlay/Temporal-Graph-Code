// TGLib Earliest Arrival baseline, aligned with run_earliest_arrival.cpp.
// Source-only workload: same timestamp.bin, sources.txt, start=0,
// warmups/rounds, and bidirectional flag. Travel duration is zero.
//
// IMPORTANT: Use IncidentLists, not OrderedEdgeList: zero-time edges at the
// same timestamp can form arbitrarily long paths, and a one-pass edge stream
// with arbitrary tie order is not equivalent to this non-strict journey model.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "algorithms/algo/bfs.h"
#include "algorithms/bench_common.h"

// TGLib's header-only C++ implementation. Add tglib_cpp/src to include dirs.
#include "algorithms/TemporalDistances.h"

DEFINE_string(graph_name, "graph", "Logical graph name used in logs.");
DEFINE_string(sources_file, "", "One original vertex ID per line.");
DEFINE_bool(tglib_check, false, "Compare TGLib against our EA on selected sources.");
DEFINE_int32(tglib_check_sources, 2, "Number of sources to verify (0 = all).");
DEFINE_int64(ea_start_time, 0, "Fixed starting time; TGLib comparison requires 0.");

// Existing helper, includes original source selection and timing/reporting.
// The bare load_source.h is intentionally included exactly once (no guard).
#include "algorithms/test/test_bfs.h"
#include "baselines/kairos/load_source.h"
#include "algorithms/algo/earliest_arrival.h"

using TGLibGraph = tglib::IncidentLists<tglib::TGNode, tglib::TemporalEdge>;

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);
  try {
    if (FLAGS_ea_start_time != 0)
      throw std::invalid_argument("TGLib source-only parity requires --ea_start_time=0");

    constexpr tglib::Time INF = std::numeric_limits<tglib::Time>::max();
    const tglib::TimeInterval interval{0, INF};
    std::unique_ptr<TGLibGraph> tg;
    std::vector<uintV> sources;
    {
    const auto t0 = Clock::now();
    TGraph G = LoadTimestampGraph();
    const double load_s = SecondsSince(t0, Clock::now());
    const size_t n = G.num_vertices();
    if (n == 0 || n > static_cast<size_t>(std::numeric_limits<tglib::NodeId>::max()))
      throw std::runtime_error("Graph size outside TGLib NodeId range");

    sources = FLAGS_sources_file.empty()
        ? PickSources(G.num_vertices(), FLAGS_num_sources, FLAGS_source_seed)
        : LoadSourcesFromFile(FLAGS_sources_file, FLAGS_num_sources);
    if (sources.empty()) throw std::runtime_error("No sources selected");
    for (uintV source : sources)
      if (source >= n) throw std::runtime_error("Source ID out of range");

    std::cout << "[graph_info] graph_name=" << FLAGS_graph_name
              << " graph_type=timestamp n=" << n << " m=" << G.num_edges()
              << " load_s=" << load_s
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << "\n";

    const auto convert_start = Clock::now();
    {
      // Convert the ALREADY LOADED directed or bidirectional CSR into TGLib.
      // Preserve vertex IDs and edge multiplicity, and set transition time 0.
      // A temporary edge vector doubles peak conversion memory; not timed.
      std::vector<tglib::TemporalEdge> edge_list;
      edge_list.reserve(G.num_edges());
      const std::vector<TGraph::Predicate> no_predicates;
      for (uintV u = 0; u < n; ++u) {
        G.for_each_edge(u, no_predicates, [&](const TGraph::Edge& e) {
          if (e.v >= n) throw std::runtime_error("Edge endpoint out of range");
          edge_list.push_back({static_cast<tglib::NodeId>(u),
                               static_cast<tglib::NodeId>(e.v),
                               static_cast<tglib::Time>(e.temporal_info), 1});
        });
      }
      if (edge_list.size() != G.num_edges())
        throw std::runtime_error("Converted edge count does not match CSR");
      tg = std::make_unique<TGLibGraph>(static_cast<tglib::NodeId>(n), edge_list);
    }
    std::cout << "[tglib_ea] container=incident_lists"
              << " n=" << tg->getNumberOfNodes()
              << " m=" << tg->getNumberOfEdges()
              << " transition_time=0 start_time=0"
              << " conversion_s=" << SecondsSince(convert_start, Clock::now())
              << "\n";

    if (FLAGS_tglib_check) {
      size_t checks = sources.size();
      if (FLAGS_tglib_check_sources > 0)
        checks = std::min(checks, static_cast<size_t>(FLAGS_tglib_check_sources));
      for (size_t i = 0; i < checks; ++i) {
        std::vector<int64_t> ours;
        TemporalEarliestArrival(sources[i], G, 0, &ours);
        const auto theirs = tglib::earliest_arrival_times(*tg,
            static_cast<tglib::NodeId>(sources[i]), interval);
        if (ours.size() != theirs.size())
          throw std::runtime_error("EA comparison length mismatch");
        for (size_t v = 0; v < ours.size(); ++v) {
          if (ours[v] != theirs[v]) {
            throw std::runtime_error("EA mismatch source=" +
                std::to_string(sources[i]) + " vertex=" + std::to_string(v) +
                " ours=" + std::to_string(ours[v]) +
                " tglib=" + std::to_string(theirs[v]));
          }
        }
        std::cout << "[tglib_ea] check_source=" << sources[i] << " result=pass\n";
      }
    }

    }  // Free the CSR before timing TGLib; no extra baseline memory retained.

    std::cout << "[tglib_ea] graph_type=timestamp"
              << " num_sources=" << sources.size()
              << " source_seed=" << FLAGS_source_seed
              << " sources_file=" << FLAGS_sources_file
              << " top_sources=" << FLAGS_top_sources
              << " start_time=0 end_time=unbounded"
              << " warmup=" << FLAGS_warmup_rounds
              << " rounds=" << FLAGS_rounds
              << " mode=tglib_incident_lists transition_time=0\n";

    auto results = RunBfsAcrossSources("[tglib_ea]", sources,
        [&](uintV s) -> size_t {
          const auto arrival = tglib::earliest_arrival_times(
              *tg, static_cast<tglib::NodeId>(s), interval);
          return static_cast<size_t>(std::count_if(arrival.begin(), arrival.end(),
              [](tglib::Time t) { return t != tglib::inf; }));
        });
    ReportTopKBfs("[tglib_ea]", results, FLAGS_top_sources);
    return EXIT_SUCCESS;
  } catch (const std::exception& e) {
    std::cerr << "[tglib_ea] ERROR: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
