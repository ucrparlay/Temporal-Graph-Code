#include "gflags/gflags.h"
#include <fstream>
#include <string>
#include "include/io.h"
#include "include/temporal_graph.h"
#include "include/utils/atomic.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

DEFINE_string(dataset, "", "Path to the dataset file (signal graph .bin)");
DEFINE_uint32(num_bins, 10, "Number of time bins to use");
DEFINE_uint32(viz_bins, 100, "Number of bins for visualization CSV");
DEFINE_string(out_csv, "interval_stats.csv", "Output CSV path for visualization");
DEFINE_bool(shuffle, false, "Shuffle timestamps after reading");
DEFINE_int64(max_edges, -1, "Max edges to read (-1 for all)");

static bool ends_with(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);
  if (FLAGS_dataset.empty()) {
    std::cerr << "Missing --dataset path\n";
    return 1;
  }
  std::ifstream in(FLAGS_dataset, std::ios::binary);
  if (!in) {
    std::cerr << "Could not open file: " << FLAGS_dataset << "\n";
    return 1;
  }

  bool is_bin = ends_with(FLAGS_dataset, ".bin");
  bool is_txt = ends_with(FLAGS_dataset, ".txt");
  if (!is_bin && !is_txt) {
    std::cerr << "Unknown file extension. Expected .bin or .txt\n";
    return 1;
  }

  uint64_t num_vertices = 0;
  uint64_t num_edges = 0;
  uint64_t min_ts = 0;
  uint64_t max_ts = 0;

  auto emit_csv = [&](uint64_t min_t, uint64_t max_t,
                      const parlay::sequence<size_t>& counts,
                      uint32_t bins, uint64_t bin_size) {
    std::ofstream out(FLAGS_out_csv);
    if (!out) {
      std::cerr << "Could not open CSV for writing: " << FLAGS_out_csv << "\n";
      return;
    }
    out << "bin,start,end,count\n";
    for (uint32_t i = 0; i < bins; ++i) {
      uint64_t start = min_t + i * bin_size;
      uint64_t end = start + bin_size - 1;
      if (i + 1 == bins || end > max_t) end = max_t;
      out << i << "," << start << "," << end << "," << counts[i] << "\n";
    }
  };

  if (is_bin) {
    auto [edges, n] =
        IO::get_unweighted_graph_edges_signal<uint32_t, uint32_t>(
            FLAGS_dataset, FLAGS_shuffle, FLAGS_max_edges);
    if (edges.empty()) {
      std::cout << "No edges found\n";
      return 0;
    }
    num_vertices = n;
    num_edges = edges.size();
    min_ts = std::get<2>(edges[0]);
    max_ts = std::get<2>(edges[0]);
    for (const auto& e : edges) {
      uint32_t ts = std::get<2>(e);
      if (ts < min_ts) min_ts = ts;
      if (ts > max_ts) max_ts = ts;
    }

    uint32_t bins = FLAGS_num_bins == 0 ? 1 : FLAGS_num_bins;
    uint64_t span = max_ts - min_ts + 1;
    uint64_t bin_size = (span + bins - 1) / bins;
    if (bin_size == 0) bin_size = 1;

    parlay::sequence<size_t> counts(bins, 0);
    parlay::parallel_for(0, edges.size(), [&](size_t i) {
      uint64_t ts = std::get<2>(edges[i]);
      uint64_t off = ts - min_ts;
      uint64_t bin = off / bin_size;
      if (bin >= bins) bin = bins - 1;
      write_add(&counts[bin], static_cast<size_t>(1));
    });

    std::cout << "num_vertices: " << num_vertices << "\n";
    std::cout << "num_edges: " << num_edges << "\n";
    std::cout << "time_range: [" << min_ts << ", " << max_ts << "]\n";
    std::cout << "bins: " << bins << " (bin_size=" << bin_size << ")\n";
    for (uint32_t i = 0; i < bins; ++i) {
      uint64_t start = min_ts + i * bin_size;
      uint64_t end = start + bin_size - 1;
      if (i + 1 == bins || end > max_ts) end = max_ts;
      std::cout << "bin " << i << ": [" << start << ", " << end
                << "] count=" << counts[i] << "\n";
    }
    uint32_t vbins = FLAGS_viz_bins == 0 ? 1 : FLAGS_viz_bins;
    uint64_t vbin_size = (span + vbins - 1) / vbins;
    if (vbin_size == 0) vbin_size = 1;
    parlay::sequence<size_t> vcounts(vbins, 0);
    parlay::parallel_for(0, edges.size(), [&](size_t i) {
      uint64_t ts = std::get<2>(edges[i]);
      uint64_t off = ts - min_ts;
      uint64_t bin = off / vbin_size;
      if (bin >= vbins) bin = vbins - 1;
      write_add(&vcounts[bin], static_cast<size_t>(1));
    });
    emit_csv(min_ts, max_ts, vcounts, vbins, vbin_size);
    std::cout << "wrote_csv: " << FLAGS_out_csv << "\n";
    return 0;
  }

  auto [n, temporal_edges] = ReadTemporalGraphFromTxt<int>(FLAGS_dataset);
  if (temporal_edges.empty()) {
    std::cout << "No edges found\n";
    return 0;
  }
  num_vertices = n;
  num_edges = temporal_edges.size();
  min_ts = temporal_edges[0].temporal_info;
  max_ts = temporal_edges[0].temporal_info;
  for (const auto& e : temporal_edges) {
    uint64_t ts = e.temporal_info;
    if (ts < min_ts) min_ts = ts;
    if (ts > max_ts) max_ts = ts;
  }

  uint32_t bins = FLAGS_num_bins == 0 ? 1 : FLAGS_num_bins;
  uint64_t span = static_cast<uint64_t>(max_ts) - min_ts + 1;
  uint64_t bin_size = (span + bins - 1) / bins;
  if (bin_size == 0) bin_size = 1;

  parlay::sequence<size_t> counts(bins, 0);
  parlay::parallel_for(0, temporal_edges.size(), [&](size_t i) {
    uint64_t ts = temporal_edges[i].temporal_info;
    uint64_t off = ts - min_ts;
    uint64_t bin = off / bin_size;
    if (bin >= bins) bin = bins - 1;
    write_add(&counts[bin], static_cast<size_t>(1));
  });

  std::cout << "num_vertices: " << num_vertices << "\n";
  std::cout << "num_edges: " << num_edges << "\n";
  std::cout << "time_range: [" << min_ts << ", " << max_ts << "]\n";
  std::cout << "bins: " << bins << " (bin_size=" << bin_size << ")\n";
  for (uint32_t i = 0; i < bins; ++i) {
    uint64_t start = min_ts + i * bin_size;
    uint64_t end = start + bin_size - 1;
    if (i + 1 == bins || end > max_ts) end = max_ts;
    std::cout << "bin " << i << ": [" << start << ", " << end
              << "] count=" << counts[i] << "\n";
  }
  uint32_t vbins = FLAGS_viz_bins == 0 ? 1 : FLAGS_viz_bins;
  uint64_t vbin_size = (span + vbins - 1) / vbins;
  if (vbin_size == 0) vbin_size = 1;
  parlay::sequence<size_t> vcounts(vbins, 0);
  parlay::parallel_for(0, temporal_edges.size(), [&](size_t i) {
    uint64_t ts = temporal_edges[i].temporal_info;
    uint64_t off = ts - min_ts;
    uint64_t bin = off / vbin_size;
    if (bin >= vbins) bin = vbins - 1;
    write_add(&vcounts[bin], static_cast<size_t>(1));
  });
  emit_csv(min_ts, max_ts, vcounts, vbins, vbin_size);
  std::cout << "wrote_csv: " << FLAGS_out_csv << "\n";

  return 0;
}
