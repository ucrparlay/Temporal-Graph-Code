#pragma once
#include "algorithms/algo/cc.h"

DEFINE_string(static_cc_impl, "ligra",
              "static CC implementation: 'afforest' = sampling union-find "
              "(PASGAL/GAP-style); 'labelprop' = original min-label "
              "propagation. Component counts are identical.");

// Pick the static CC variant.
inline CCResult RunStaticCCImpl(const StaticGraph& SG) {
  return StaticCC(SG);
  if (FLAGS_static_cc_impl == "labelprop") return StaticCC_LabelProp(SG);
  return StaticCC_Afforest(SG);
}
void RunTimestampTemporalCCBenchmark(const TGraph& G,
                                     int32_t ts_start,
                                     int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
        std::cerr
            << "[temporal_cc] Warning: CC requires undirected graph. "
               "Consider using --bidirectional=true.\n";
    }

    // Warmup: Ligra CC
    RunWarmup("[temporal_cc]", [&]() {
        return TemporalCC_ligra(G, preds);
    });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;

    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
        auto t0 = Clock::now();
        auto result = TemporalCC_ligra(G, preds);

        auto t1 = Clock::now();

        double elapsed = SecondsSince(t0, t1);
        total_time += elapsed;

        // Statistics outside timed region.
        auto [num_components, largest] =
            CountComponents(result.component_ids);

        last_num_comp = num_components;
        last_largest = largest;
        last_iters = result.iterations;

        std::cout << "[temporal_cc] round=" << r
                  << " components=" << num_components
                  << " largest=" << largest
                  << " iters=" << result.iterations
                  << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_cc] avg_time_s="
              << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters << "\n";
}
template <class Graph>
void RunIntervalTemporalCCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end) {

    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_cc] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
        std::cerr
            << "[temporal_cc] Warning: CC requires undirected graph. "
               "Consider using --bidirectional=true.\n";
    }

    // Warmup: no component statistics.
    RunWarmup("[temporal_cc]", [&]() {
        return TemporalCC_ligra<Graph>(G, preds);
    });

    double total_time = 0.0;
    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;

    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
        auto t0 = Clock::now();

        auto result = TemporalCC_ligra<Graph>(G, preds);

        auto t1 = Clock::now();

        double elapsed = SecondsSince(t0, t1);
        total_time += elapsed;
        last_iters = result.iterations;

        bool is_last = (r + 1 == FLAGS_rounds);

        if (is_last) {
            FillCCStats(result);
            last_num_comp = result.num_components;
            last_largest = result.largest_component;
        }

        std::cout << "[temporal_cc] round=" << r
                  << " iters=" << result.iterations
                  << " time_s=" << elapsed;

        if (is_last) {
            std::cout << " components=" << last_num_comp
                      << " largest=" << last_largest;
        }

        std::cout << "\n";
    }

    std::cout << "[temporal_cc] avg_time_s="
              << (total_time / FLAGS_rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << "\n";
}
void RunTimestampStaticCCBenchmark(
    const TGraph& G, int32_t ts_start, int32_t ts_end) {

    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    const bool is_ligra = (FLAGS_static_cc_impl == "ligra");

    std::cout << "[static_cc] ts_window=["
              << ts_start << "," << ts_end << "]"
              << " bidirectional="
              << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " impl=" << FLAGS_static_cc_impl
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
        std::cerr
            << "[static_cc] Warning: CC requires undirected graph. "
               "Consider using --bidirectional=true.\n";
    }

    const size_t threshold_graph_edges = G.num_edges();

    auto run_cc = [&]() -> CCResult {
        if (is_ligra) {
            return StaticCC_Ligra_Kernel(
                SG,
                threshold_graph_edges);
        }
        return RunStaticCCImpl(SG);
    };

    RunWarmup("[static_cc]", [&]() {
        return run_cc();
    });

    double total_time = 0.0;
    double total_stats = 0.0;
    double total_full = 0.0;

    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;

    for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
        auto t0 = Clock::now();

        auto result = run_cc();

        auto t1 = Clock::now();

        const double elapsed = SecondsSince(t0, t1);

        double stats_s = 0.0;

        if (is_ligra) {
            auto stats_t0 = Clock::now();

            FillCCStats(result);

            auto stats_t1 = Clock::now();

            stats_s = SecondsSince(stats_t0, stats_t1);
        }

        const double full_s = elapsed + stats_s;

        total_time += elapsed;
        total_stats += stats_s;
        total_full += full_s;

        last_num_comp = result.num_components;
        last_largest = result.largest_component;
        last_iters = result.iterations;

        std::cout << "[static_cc] round=" << r
                  << " components=" << result.num_components
                  << " largest=" << result.largest_component
                  << " iters=" << result.iterations
                  << " time_s=" << elapsed
                  << " stats_s=" << stats_s
                  << " full_s=" << full_s
                  << " stats_in_kernel="
                  << (is_ligra ? "false" : "true")
                  << "\n";
    }

    const double rounds = static_cast<double>(FLAGS_rounds);

    std::cout << "[static_cc] avg_time_s="
              << (total_time / rounds)
              << " avg_stats_s=" << (total_stats / rounds)
              << " avg_full_s=" << (total_full / rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time
              << "\n";
}

template <class Graph>
void RunIntervalStaticCCBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end) {

    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    const bool is_ligra = (FLAGS_static_cc_impl == "ligra");

    std::cout << "[static_cc] ts_window=["
              << ts_start << "," << ts_end << "]"
              << " bidirectional="
              << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " impl=" << FLAGS_static_cc_impl
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
        std::cerr
            << "[static_cc] Warning: CC requires undirected graph. "
               "Consider using --bidirectional=true.\n";
    }

    const size_t threshold_graph_edges = G.num_edges();

    auto run_cc = [&]() -> CCResult {
        if (is_ligra) {
            return StaticCC_Ligra_Kernel(
                SG,
                threshold_graph_edges);
        }
        return RunStaticCCImpl(SG);
    };

    RunWarmup("[static_cc]", [&]() {
        return run_cc();
    });

    double total_time = 0.0;
    double total_stats = 0.0;
    double total_full = 0.0;

    size_t last_num_comp = 0;
    size_t last_largest = 0;
    int last_iters = 0;

    for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
        auto t0 = Clock::now();

        auto result = run_cc();

        auto t1 = Clock::now();

        const double elapsed = SecondsSince(t0, t1);

        double stats_s = 0.0;

        if (is_ligra) {
            auto stats_t0 = Clock::now();

            FillCCStats(result);

            auto stats_t1 = Clock::now();

            stats_s = SecondsSince(stats_t0, stats_t1);
        }

        const double full_s = elapsed + stats_s;

        total_time += elapsed;
        total_stats += stats_s;
        total_full += full_s;

        last_num_comp = result.num_components;
        last_largest = result.largest_component;
        last_iters = result.iterations;

        std::cout << "[static_cc] round=" << r
                  << " components=" << result.num_components
                  << " largest=" << result.largest_component
                  << " iters=" << result.iterations
                  << " time_s=" << elapsed
                  << " stats_s=" << stats_s
                  << " full_s=" << full_s
                  << " stats_in_kernel="
                  << (is_ligra ? "false" : "true")
                  << "\n";
    }

    const double rounds = static_cast<double>(FLAGS_rounds);

    std::cout << "[static_cc] avg_time_s="
              << (total_time / rounds)
              << " avg_stats_s=" << (total_stats / rounds)
              << " avg_full_s=" << (total_full / rounds)
              << " components=" << last_num_comp
              << " largest=" << last_largest
              << " iters=" << last_iters
              << " extract_s=" << extract_time
              << "\n";
}
