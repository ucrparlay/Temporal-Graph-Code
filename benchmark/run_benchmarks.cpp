#include "algorithms/test/test_bfs.h"
#include "algorithms/test/test_kcore.h"


int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);


  if (FLAGS_graph_type == "timestamp"|| FLAGS_graph_type == "both") {
    std::cout << "\nLoading timestamp graph..."<<std::endl;
    auto t_load0 = Clock::now();
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[timestamp graph] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";
    
    auto windows=GetTimeWindowsFromFlags();
    for(size_t i=0;i<windows.size();i++){
        const auto& tw=windows[i];
        RunTimestampStaticBFSBenchmark(G,tw.start,tw.end);
        RunTimestampTemporalBFSBenchmark(G,tw.start,tw.end);
        RunTimestampStaticKCoreHBBenchmark(G,tw.start,tw.end);
        RunTimestampTemporalKCoreHBBenchmark(G,tw.start,tw.end);

    }
    return 0;
  }

  if (FLAGS_graph_type == "interval"|| FLAGS_graph_type == "both") {
    std::cout << "\nLoading interval graph..."<<std::endl;
    auto t_load0 = Clock::now();
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "\n[interval graph] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";
        auto windows=GetTimeWindowsFromFlags();
    for(size_t i=0;i<windows.size();i++){
        const auto& tw=windows[i];
        RunIntervalStaticBFSBenchmark(G,tw.start,tw.start);
        RunIntervalTemporalBFSBenchmark(G,tw.start,tw.start);
        RunIntervalStaticKCoreHBBenchmark(G,tw.start,tw.start);
        RunIntervalTemporalKCoreHBBenchmark(G,tw.start,tw.start);
    }
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' ,'interval' or 'both')\n";
  return 1;
}

// Example:
// ./run_benchmarks   --graph_type=both   --input=/data/phwang/dataset/wikipedia.bin   --format=bin   --ts_start_seq=1200000000,1300000000,1400000000   --ts_end_seq=1300000000,1400000000,1500000000   --source=171   --rounds=3   --bidirectional=true   --temporal_bfs_use_streaming=true