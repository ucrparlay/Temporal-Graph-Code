#include <iostream>
#include <string>
#include <tuple>

#include "io.h"
#include "parlay/primitives.h"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "Usage: ts_range <graph.bin>\n";
    return 1;
  }

  std::string filename = argv[1];
  IO::GraphHeader header(filename);

  if (header.if_signal_graph) {
    auto [tuples, n_raw] =
        IO::get_unweighted_graph_edges_signal<uint32_t, uint32_t>(
            filename, /*shuffle=*/false, /*max_edges_to_read=*/-1);

    if (tuples.empty()) {
      std::cerr << "No edges in " << filename << "\n";
      return 1;
    }

    auto timestamps = parlay::map(
        tuples, [](const auto& t) { return std::get<2>(t); });

    uint32_t min_ts = parlay::reduce(timestamps, parlay::minimum<uint32_t>());
    uint32_t max_ts = parlay::reduce(timestamps, parlay::maximum<uint32_t>());

    std::cout << n_raw << " " << tuples.size() << " " << min_ts << " "
              << max_ts << std::endl;
  } else {
    auto [tuples, n_raw] = IO::get_unweighted_graph_edges<uint32_t, uint32_t>(
        filename, /*shuffle=*/false, /*max_edges_to_read=*/-1);

    if (tuples.empty()) {
      std::cerr << "No edges in " << filename << "\n";
      return 1;
    }

    auto timestamps = parlay::map(
        tuples, [](const auto& t) { return std::get<3>(t); });

    uint32_t min_ts = parlay::reduce(timestamps, parlay::minimum<uint32_t>());
    uint32_t max_ts = parlay::reduce(timestamps, parlay::maximum<uint32_t>());

    std::cout << n_raw << " " << tuples.size() << " " << min_ts << " "
              << max_ts << std::endl;
  }
  return 0;
}
