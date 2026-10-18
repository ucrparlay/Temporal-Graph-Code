#pragma once
#include "algorithms/algo/kcore.h"
void RunTimestampTemporalKCoreHBBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {

    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_kcore_hb] ts_window=[" << ts_start << ","
              << ts_end << "]"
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
}
template <class Graph>
void RunIntervalTemporalKCoreHBBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_kcore_hb] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[temporal_kcore_hb] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore_hb]",
              [&]() { return TemporalKCoreHB<Graph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCoreHB<Graph, IvEdge, IvPred>(G, preds);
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
}

void RunTimestampStaticKCoreHBBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_kcore_hb] ts_window=[" << ts_start << ","
              << ts_end << "]"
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
}
template <class Graph>
void RunIntervalStaticKCoreHBBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_kcore_hb] ts_window=[" << ts_start << ","
              << ts_end << "]"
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
}

void RunTimestampStaticKCoreBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_kcore] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore]", [&]() { return StaticKCore(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCore(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
}

template <class Graph>
void RunIntervalStaticKCoreBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);
    auto [eg, extract_time] = ExtractStaticGraph(G, preds);
    StaticGraph SG = std::move(eg);
    EmitQueryInfo(SG);

    std::cout << "[static_kcore] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr << "[static_kcore] Warning: KCore assumes symmetric graph. "
                   "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[static_kcore]", [&]() { return StaticKCore(SG); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = StaticKCore(SG);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[static_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[static_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest
              << " extract_s=" << extract_time << "\n";
}

void RunTimestampTemporalKCoreBenchmark(const TGraph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeWindowPredicates(ts_start, ts_end);

    std::cout << "[temporal_kcore] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=timestamp\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_kcore] Warning: KCore assumes symmetric graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore]", [&]() { return TemporalKCore<TGraph, TEdge, Pred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCore<TGraph, TEdge ,Pred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[temporal_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest << "\n";
}
template <class Graph>
void RunIntervalTemporalKCoreBenchmark(const Graph& G,int32_t ts_start, int32_t ts_end) {
    auto preds = MakeIntervalPredicates(ts_start, ts_end);

    std::cout << "[temporal_kcore] ts_window=[" << ts_start << ","
              << ts_end << "]"
              << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
              << " rounds=" << FLAGS_rounds
              << " graph_type=interval\n";

    if (!FLAGS_bidirectional) {
      std::cerr
          << "[temporal_kcore] Warning: KCore assumes symmetric graph. "
             "Consider using --bidirectional=true.\n";
    }

    RunWarmup("[temporal_kcore]", [&]() { return TemporalKCore<Graph, IvEdge, IvPred>(G, preds); });

    double total_time = 0.0;
    uintV last_largest = 0;
    for (uint32_t r = 0; r < FLAGS_rounds; r++) {
      auto t0 = Clock::now();
      auto result = TemporalKCore<Graph, IvEdge, IvPred>(G, preds);
      auto t1 = Clock::now();
      double elapsed = SecondsSince(t0, t1);
      total_time += elapsed;
      last_largest = result.largest_core;
      std::cout << "[temporal_kcore] round=" << r
                << " largest_core=" << result.largest_core
                << " time_s=" << elapsed << "\n";
    }

    std::cout << "[temporal_kcore] avg_time_s=" << (total_time / FLAGS_rounds)
              << " largest_core=" << last_largest << "\n";
}

static inline const char* KCoreKImplName(
    kcore_fixed_sampled::KCoreKImpl impl) {
  using kcore_fixed_sampled::KCoreKImpl;
  switch (impl) {
    case KCoreKImpl::kAuto:
      return "auto";
    case KCoreKImpl::kSampled:
      return "sampled";
    case KCoreKImpl::kSimple:
      return "simple";
  }
  return "unknown";
}

// Optional per-query timings for aggregating an entire (window, k) workload.
// avg_algorithm_s excludes warmup; static extract_s is paid once per query.
struct TimestampKCoreKTiming {
  double avg_algorithm_s = 0.0;
  double extract_s = 0.0;
  uintV kcore_size = 0;
};

void RunTimestampTemporalKCoreKBenchmark(
    const TGraph& G, int32_t ts_start, int32_t ts_end, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack,
    TimestampKCoreKTiming* timing_out = nullptr) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);

  std::cout << "[temporal_kcore_k]"
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << K
            << " impl=" << KCoreKImplName(impl)
            << " sample_slack=" << min_slack
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp\n";

  if (!FLAGS_bidirectional) {
    std::cerr << "[temporal_kcore_k] Warning: KCore assumes symmetric graph. "
                 "Consider using --bidirectional=true.\n";
  }

  RunWarmup("[temporal_kcore_k]", [&]() {
    return TemporalKCoreFixedSelect<TGraph, TEdge, Pred>(
        G, preds, K, impl, min_slack);
  });

  double total_time = 0.0;
  uintV last_size = 0;

  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    auto result = TemporalKCoreFixedSelect<TGraph, TEdge, Pred>(
        G, preds, K, impl, min_slack);
    auto t1 = Clock::now();

    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;

    std::cout << "[temporal_kcore_k]"
              << " round=" << r
              << " k=" << K
              << " kcore_size=" << result.kcore_size
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_kcore_k]"
            << " avg_time_s=" << (total_time / FLAGS_rounds)
            << " k=" << K
            << " kcore_size=" << last_size
            << " impl=" << KCoreKImplName(impl)
            << "\n";
  if (timing_out) {
    timing_out->avg_algorithm_s = total_time / FLAGS_rounds;
    timing_out->extract_s = 0.0;
    timing_out->kcore_size = last_size;
  }
}

void RunTimestampStaticKCoreKBenchmark(
    const TGraph& G, int32_t ts_start, int32_t ts_end, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack,
    TimestampKCoreKTiming* timing_out = nullptr) {
  auto preds = MakeWindowPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);

  std::cout << "[static_kcore_k]"
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << K
            << " impl=" << KCoreKImplName(impl)
            << " sample_slack=" << min_slack
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds
            << " graph_type=timestamp\n";

  if (!FLAGS_bidirectional) {
    std::cerr << "[static_kcore_k] Warning: KCore assumes symmetric graph. "
                 "Consider using --bidirectional=true.\n";
  }

  RunWarmup("[static_kcore_k]", [&]() {
    return StaticKCoreFixedSelect(SG, K, impl, min_slack);
  });

  double total_time = 0.0;
  uintV last_size = 0;

  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    auto result = StaticKCoreFixedSelect(SG, K, impl, min_slack);
    auto t1 = Clock::now();

    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;

    std::cout << "[static_kcore_k]"
              << " round=" << r
              << " k=" << K
              << " kcore_size=" << result.kcore_size
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[static_kcore_k]"
            << " avg_time_s=" << (total_time / FLAGS_rounds)
            << " k=" << K
            << " kcore_size=" << last_size
            << " impl=" << KCoreKImplName(impl)
            << " extract_s=" << extract_time
            << "\n";
  if (timing_out) {
    timing_out->avg_algorithm_s = total_time / FLAGS_rounds;
    timing_out->extract_s = extract_time;
    timing_out->kcore_size = last_size;
  }
}

template <class Graph>
void RunIntervalTemporalKCoreKBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);

  std::cout << "[temporal_kcore_k]"
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << K
            << " impl=" << KCoreKImplName(impl)
            << " sample_slack=" << min_slack
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds
            << " graph_type=interval\n";

  if (!FLAGS_bidirectional) {
    std::cerr << "[temporal_kcore_k] Warning: KCore assumes symmetric graph. "
                 "Consider using --bidirectional=true.\n";
  }

  RunWarmup("[temporal_kcore_k]", [&]() {
    return TemporalKCoreFixedSelect<Graph, IvEdge, IvPred>(
        G, preds, K, impl, min_slack);
  });

  double total_time = 0.0;
  uintV last_size = 0;

  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    auto result = TemporalKCoreFixedSelect<Graph, IvEdge, IvPred>(
        G, preds, K, impl, min_slack);
    auto t1 = Clock::now();

    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;

    std::cout << "[temporal_kcore_k]"
              << " round=" << r
              << " k=" << K
              << " kcore_size=" << result.kcore_size
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[temporal_kcore_k]"
            << " avg_time_s=" << (total_time / FLAGS_rounds)
            << " k=" << K
            << " kcore_size=" << last_size
            << " impl=" << KCoreKImplName(impl)
            << "\n";
}

template <class Graph>
void RunIntervalStaticKCoreKBenchmark(
    const Graph& G, int32_t ts_start, int32_t ts_end, uintV K,
    kcore_fixed_sampled::KCoreKImpl impl, uintV min_slack) {
  auto preds = MakeIntervalPredicates(ts_start, ts_end);
  auto [eg, extract_time] = ExtractStaticGraph(G, preds);
  StaticGraph SG = std::move(eg);
  EmitQueryInfo(SG);

  std::cout << "[static_kcore_k]"
            << " ts_window=[" << ts_start << "," << ts_end << "]"
            << " k=" << K
            << " impl=" << KCoreKImplName(impl)
            << " sample_slack=" << min_slack
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds
            << " graph_type=interval\n";

  if (!FLAGS_bidirectional) {
    std::cerr << "[static_kcore_k] Warning: KCore assumes symmetric graph. "
                 "Consider using --bidirectional=true.\n";
  }

  RunWarmup("[static_kcore_k]", [&]() {
    return StaticKCoreFixedSelect(SG, K, impl, min_slack);
  });

  double total_time = 0.0;
  uintV last_size = 0;

  for (uint32_t r = 0; r < FLAGS_rounds; ++r) {
    auto t0 = Clock::now();
    auto result = StaticKCoreFixedSelect(SG, K, impl, min_slack);
    auto t1 = Clock::now();

    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_size = result.kcore_size;

    std::cout << "[static_kcore_k]"
              << " round=" << r
              << " k=" << K
              << " kcore_size=" << result.kcore_size
              << " time_s=" << elapsed << "\n";
  }

  std::cout << "[static_kcore_k]"
            << " avg_time_s=" << (total_time / FLAGS_rounds)
            << " k=" << K
            << " kcore_size=" << last_size
            << " impl=" << KCoreKImplName(impl)
            << " extract_s=" << extract_time
            << "\n";
}