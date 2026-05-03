#include "algorithms/static/static_common.h"
#include "algorithms/algo/kcore.h"
#include "hashbag.h"

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[static_kcore_hb] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_kcore_hb] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_kcore_hb] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore_hb] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore_hb]", [&]() { return StaticKCoreHB(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCoreHB(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore_hb] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore_hb] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[static_kcore_hb] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);

    std::cout << "[static_kcore_hb] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore_hb] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore_hb]", [&]() { return StaticKCoreHB(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCoreHB(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore_hb] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore_hb] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
