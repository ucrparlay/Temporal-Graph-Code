#define WEIGHTED_TEMPORAL 1

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <string>

#include "core/TemporalGraphV2.h"
#include "cilk/cilk_api.h"

#ifndef __GLIBCXX__
#error "Map node size accounting requires libstdc++."
#endif

namespace {

using IntervalT = core::WghTemporalEdgeTupleSlice;
using TGERType = core::TGER<1, 2, IntervalT>;
using TGERNode = core::TGERNode<IntervalT>;
using Histogram = stats::DensityHistogram2D<core::Timestamp>;
using Counter = boost::histogram::accumulators::count<size_t, true>;

using TGERMap =
    std::map<const core::VertexId, std::unique_ptr<TGERType>>;

using HistMap =
    std::map<const core::VertexId, std::unique_ptr<Histogram>>;

constexpr size_t kMinDegreeCutoff = 2048;
constexpr unsigned kHistogramBinsPerAxis = 100;

// Read current or peak resident memory on Linux.
uint64_t ReadProcStatusBytes(const std::string& field) {
  std::ifstream file("/proc/self/status");

  std::string key;
  while (file >> key) {
    if (key == field + ":") {
      uint64_t kib = 0;
      file >> kib;
      return kib * 1024ULL;
    }

    std::string rest;
    std::getline(file, rest);
  }

  return 0;
}

// Obtain Boost histogram's actual number of bins,
// including underflow and overflow bins.
uint64_t HistogramBinCount() {
  namespace bh = boost::histogram;

  auto h = bh::make_histogram_with(
      bh::dense_storage<Counter>(),
      bh::axis::regular<>(
          kHistogramBinsPerAxis, 0.0, 1.0),
      bh::axis::regular<>(
          kHistogramBinsPerAxis, 0.0, 1.0));

  return static_cast<uint64_t>(h.size());
}

struct SizeStats {
  uint64_t num_vertices = 0;
  uint64_t num_edges = 0;

  uint64_t indexed_out_vertices = 0;
  uint64_t indexed_in_vertices = 0;

  uint64_t indexed_out_edges = 0;
  uint64_t indexed_in_edges = 0;

  uint64_t tger_objects_bytes = 0;
  uint64_t tger_nodes_bytes = 0;
  uint64_t tger_values_bytes = 0;

  uint64_t histogram_objects_bytes = 0;
  uint64_t histogram_bins_bytes = 0;

  uint64_t map_nodes_bytes = 0;
  uint64_t counters_bytes = 0;
  uint64_t temporal_graph_object_bytes = 0;

  uint64_t IndexBytes() const {
    return tger_objects_bytes +
           tger_nodes_bytes +
           tger_values_bytes +
           histogram_objects_bytes +
           histogram_bins_bytes +
           map_nodes_bytes +
           counters_bytes +
           temporal_graph_object_bytes;
  }
};

// Calculate the retained allocation-requested size
// corresponding to TemporalGraphV2's build logic.
//
// This is performed AFTER building the index,
// and does not affect the reported build time.
template <class Vertex>
SizeStats CalculateIndexAllocationBytes(
    const graph<Vertex>& G,
    uint64_t bins_per_histogram) {

  SizeStats s;

  s.num_vertices = static_cast<uint64_t>(G.n);
  s.num_edges = static_cast<uint64_t>(G.m);

  // Kairos builds separate outgoing/incoming TGERs
  // only for vertices meeting the degree cutoff.
  for (uint64_t i = 0; i < s.num_vertices; ++i) {
    auto u = G.V[i];

    const uint64_t out_degree =
        static_cast<uint64_t>(u.getOutDegree());

    const uint64_t in_degree =
        static_cast<uint64_t>(u.getInDegree());

    if (out_degree >= kMinDegreeCutoff) {
      ++s.indexed_out_vertices;
      s.indexed_out_edges += out_degree;
    }

    if (in_degree >= kMinDegreeCutoff) {
      ++s.indexed_in_vertices;
      s.indexed_in_edges += in_degree;
    }
  }

  const uint64_t num_tgers =
      s.indexed_out_vertices +
      s.indexed_in_vertices;

  const uint64_t indexed_edge_copies =
      s.indexed_out_edges +
      s.indexed_in_edges;

  // TGER allocation model:
  //
  // 1. One TGER object for each indexed adjacency.
  //
  // 2. TGER::Init allocates an opt_nodes_ array
  //    containing degree TGERNode objects.
  //
  // 3. BuildHelper allocates one IntervalT per edge,
  //    distributed across internal and leaf nodes.

  s.tger_objects_bytes =
      num_tgers * sizeof(TGERType);

  s.tger_nodes_bytes =
      indexed_edge_copies * sizeof(TGERNode);

  s.tger_values_bytes =
      indexed_edge_copies * sizeof(IntervalT);

  // One histogram for every constructed TGER.
  //
  // sizeof(Histogram) covers its object members,
  // but not the dynamically allocated bin array.

  s.histogram_objects_bytes =
      num_tgers * sizeof(Histogram);

  s.histogram_bins_bytes =
      num_tgers *
      bins_per_histogram *
      sizeof(Counter);

  // TemporalGraphV2 initializes four std::map
  // containers with one entry per vertex:
  //
  // in_edges_, out_edges_,
  // in_hist2d_, out_hist2d_.
  //
  // This uses libstdc++'s internal RB-tree node
  // type to include node metadata and padding.

  using TGERMapNode =
      std::_Rb_tree_node<TGERMap::value_type>;

  using HistMapNode =
      std::_Rb_tree_node<HistMap::value_type>;

  s.map_nodes_bytes =
      2ULL * s.num_vertices *
          sizeof(TGERMapNode) +
      2ULL * s.num_vertices *
          sizeof(HistMapNode);

  // Eight per-worker uintT arrays.
  const uint64_t workers =
      static_cast<uint64_t>(
          __cilkrts_get_nworkers());

  s.counters_bytes =
      8ULL * workers * sizeof(uintT);

  // Includes the four map headers and other
  // scalar members of TemporalGraphV2.
  s.temporal_graph_object_bytes =
      sizeof(core::TemporalGraphV2);

  return s;
}

void PrintBytes(
    const std::string& name,
    uint64_t bytes) {

  std::cout << name << "=" << bytes << "\n";
}

void PrintMemory(
    const std::string& name,
    uint64_t bytes) {

  PrintBytes(name + "_bytes", bytes);

  constexpr double GiB =
      1024.0 * 1024.0 * 1024.0;

  std::cout << name << "_gib="
            << static_cast<double>(bytes) / GiB
            << "\n";
}

}  // namespace

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 2) {
    std::cerr
        << "Usage: " << argv[0]
        << " input_file\n"
        << "input_file: weighted temporal graph "
        << "in Ligra format\n";

    return 1;
  }

  using Clock = std::chrono::steady_clock;

  std::cout << std::fixed
            << std::setprecision(6);

  const uint64_t bins_per_histogram =
      HistogramBinCount();

  const uint64_t rss_before =
      ReadProcStatusBytes("VmRSS");

  // --------------------------------------------------
  // Step 1: Read Ligra CSR.
  // --------------------------------------------------

  std::cerr << "Reading Ligra CSR...\n";

  const auto read_begin = Clock::now();

  graph<symmetricVertex> G =
      readGraph<symmetricVertex>(
          argv[1],
          false,  // compressed
          true,   // symmetric
          false,  // binary
          false   // mmap
      );

  const auto read_end = Clock::now();

  const uint64_t rss_after_csr =
      ReadProcStatusBytes("VmRSS");

  // --------------------------------------------------
  // Step 2: Build TemporalGraphV2.
  // --------------------------------------------------

  std::cerr
      << "Building Kairos TemporalGraphV2...\n";

  const auto build_begin = Clock::now();

  TemporalGraphV2 t_graph(
      G,
      ordering_predicates::PathStitchingOp::kNone,
      false,              // should_use_pmem
      kMinDegreeCutoff
  );

  const auto build_end = Clock::now();

  // Capture memory before statistics traversal.
  const uint64_t rss_after_index =
      ReadProcStatusBytes("VmRSS");

  const uint64_t peak_rss =
      ReadProcStatusBytes("VmHWM");

  // --------------------------------------------------
  // Step 3: Compute index space.
  //
  // No BFS / CC / KCore is executed.
  // --------------------------------------------------

  std::cerr
      << "Calculating index allocation sizes...\n";

  const SizeStats s =
      CalculateIndexAllocationBytes(
          G, bins_per_histogram);

  const double csr_read_seconds =
      std::chrono::duration<double>(
          read_end - read_begin).count();

  const double index_build_seconds =
      std::chrono::duration<double>(
          build_end - build_begin).count();

  // --------------------------------------------------
  // Step 4: Print results.
  // --------------------------------------------------

  const std::string prefix = "[kairos_size] ";

  std::cout << prefix
            << "num_vertices="
            << s.num_vertices << "\n";

  std::cout << prefix
            << "num_edges="
            << s.num_edges << "\n";

  std::cout << prefix
            << "min_degree_cutoff="
            << kMinDegreeCutoff << "\n";

  std::cout << prefix
            << "histogram_bins_per_instance="
            << bins_per_histogram << "\n";

  std::cout << prefix
            << "indexed_out_vertices="
            << s.indexed_out_vertices << "\n";

  std::cout << prefix
            << "indexed_in_vertices="
            << s.indexed_in_vertices << "\n";

  std::cout << prefix
            << "indexed_out_edges="
            << s.indexed_out_edges << "\n";

  std::cout << prefix
            << "indexed_in_edges="
            << s.indexed_in_edges << "\n";

  // TGER memory.
  PrintBytes(
      prefix + "tger_objects_bytes",
      s.tger_objects_bytes);

  PrintBytes(
      prefix + "tger_nodes_bytes",
      s.tger_nodes_bytes);

  PrintBytes(
      prefix + "tger_values_bytes",
      s.tger_values_bytes);

  // Histogram memory.
  PrintBytes(
      prefix + "histogram_objects_bytes",
      s.histogram_objects_bytes);

  PrintBytes(
      prefix + "histogram_bins_bytes",
      s.histogram_bins_bytes);

  // Auxiliary structures.
  PrintBytes(
      prefix + "map_nodes_bytes",
      s.map_nodes_bytes);

  PrintBytes(
      prefix + "counters_bytes",
      s.counters_bytes);

  PrintBytes(
      prefix + "temporal_graph_object_bytes",
      s.temporal_graph_object_bytes);

  // Total temporal index size, excluding Ligra CSR.
  PrintMemory(
      prefix + "index",
      s.IndexBytes());

  // Process memory statistics.
  PrintMemory(
      prefix + "rss_before",
      rss_before);

  PrintMemory(
      prefix + "rss_after_csr",
      rss_after_csr);

  PrintMemory(
      prefix + "rss_after_index",
      rss_after_index);

  PrintMemory(
      prefix + "peak_rss",
      peak_rss);

  std::cout << prefix
            << "index_rss_delta_bytes="
            << (static_cast<int64_t>(rss_after_index) -
                static_cast<int64_t>(rss_after_csr))
            << "\n";

  // Timings.
  std::cout << prefix
            << "csr_read_s="
            << csr_read_seconds << "\n";

  std::cout << prefix
            << "index_build_s="
            << index_build_seconds << "\n";

  // Follow Kairos' original graph ownership convention.
  G.del();

  return 0;
}

int main(int argc, char* argv[]) {
  return parallel_main(argc, argv);
}
