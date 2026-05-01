#include "algorithms/bench_common.h"
#include "hashbag.h"

struct KCoreResult {
  parlay::sequence<uintV> core_numbers;
  uintV largest_core;
};

// Atomically decrements *a if *a > bound. Returns {old_value, succeeded}.
static inline std::pair<uintV, bool> fetch_and_add_bounded(uintV* a, uintV bound) {
  uintV oldV;
  do {
    oldV = *a;
    if (oldV <= bound) return {oldV, false};
  } while (!atomic_compare_and_swap(a, oldV, oldV - 1));
  return {oldV, true};
}

template <class GraphT, class EdgeT, class PredT>
KCoreResult TemporalKCoreHB(const GraphT& G, const std::vector<PredT>& preds) {
  uintV n = G.num_vertices();
  VertexSet all = AllVertices(n);

  // Precompute filtered adjacency (same as original temporal kcore)
  auto adj = G.vertex_map(all, [&](uintV u) {
    return G.get_edges(u, preds);
  });
  auto degrees = parlay::tabulate<uintV>(
      n, [&](size_t u) { return (uintV)adj[u].size(); });

  auto core_numbers = parlay::sequence<uintV>(n, 0);
  auto frontier = parlay::sequence<uintV>::uninitialized(n);

  constexpr uintV NUM_BUCKETS = 16;
  uintV max_deg = parlay::reduce(degrees, parlay::maximum<uintV>());
  uintV max_core = 0;

  auto buckets = parlay::tabulate<hashbag<uintV>>(
      NUM_BUCKETS, [&](size_t) { return hashbag<uintV>(n); });

  for (uintV k = 0; k <= max_deg; k += NUM_BUCKETS) {
    max_deg = parlay::reduce(degrees, parlay::maximum<uintV>());
    if (max_deg < k) break;

    // Seed buckets: vertices whose current degree falls in [k, k+NUM_BUCKETS)
    parlay::parallel_for(0, n, [&](size_t idx) {
      uintV v = (uintV)idx;
      uintV d = degrees[v];
      if (d >= k && d < k + NUM_BUCKETS) {
        buckets[d - k].insert(v);
      }
    });

    for (uintV i = 0; i < NUM_BUCKETS; i++) {
      size_t size = buckets[i].pack_into(make_slice(frontier));
      while (size) {
        parlay::parallel_for(0, size, [&](size_t j) {
          uintV u = frontier[j];
          if (degrees[u] != k + i) return;  // stale entry — skip
          write_max(&max_core, k + i);
          core_numbers[u] = k + i;
          for (const auto& e : adj[u]) {
            uintV v = e.v;
            auto [old_deg, succeeded] = fetch_and_add_bounded(&degrees[v], k + i);
            if (succeeded) {
              uintV new_deg = old_deg - 1;
              if (new_deg >= k && new_deg < k + NUM_BUCKETS) {
                buckets[new_deg - k].insert(v);
              }
            }
          }
        });
        size = buckets[i].pack_into(make_slice(frontier));
      }
    }
  }

  return {std::move(core_numbers), max_core};
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[temporal_kcore_hb] Loading graph...\n";
  auto t_load0 = Clock::now();

  if (FLAGS_graph_type == "timestamp") {
    TGraph G = LoadTimestampGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_kcore_hb] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeWindowPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_kcore_hb] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[temporal_kcore_hb] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore_hb]",
              [&]() { return TemporalKCoreHB<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCoreHB<TGraph, TEdge, Pred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[temporal_kcore_hb] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_kcore_hb] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest << "\n";
    return 0;
  }

  if (FLAGS_graph_type == "interval") {
    IvGraph G = LoadIntervalGraph();
    auto t_load1 = Clock::now();
    std::cout << "[temporal_kcore_hb] n=" << G.num_vertices()
              << " m=" << G.num_edges()
              << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

    auto preds = MakeIntervalPredicates(FLAGS_ts_start, FLAGS_ts_end);

    std::cout << "[temporal_kcore_hb] ts_window=[" << FLAGS_ts_start << ","
              << FLAGS_ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[temporal_kcore_hb] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore_hb]",
              [&]() { return TemporalKCoreHB<IvGraph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCoreHB<IvGraph, IvEdge, IvPred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[temporal_kcore_hb] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_kcore_hb] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest << "\n";
    return 0;
  }

  std::cerr << "Error: unknown --graph_type=" << FLAGS_graph_type
            << " (use 'timestamp' or 'interval')\n";
  return 1;
}
