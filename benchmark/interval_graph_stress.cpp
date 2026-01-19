#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <tuple>
#include <vector>

// O(1) sampling after O(n) build.
struct AliasSampler {
  uint32_t n = 0;
  std::vector<double> prob;     // in [0,1]
  std::vector<uint32_t> alias;  // index

  std::uniform_int_distribution<uint32_t> pick_idx;
  std::uniform_real_distribution<double> pick_coin;

  void Build(const std::vector<uint64_t>& w) {
    n = static_cast<uint32_t>(w.size());
    prob.assign(n, 1.0);
    alias.resize(n);
    for (uint32_t i = 0; i < n; i++) alias[i] = i;

    pick_idx = std::uniform_int_distribution<uint32_t>(0, n ? (n - 1) : 0);
    pick_coin = std::uniform_real_distribution<double>(0.0, 1.0);

    if (n == 0) return;

    long double sum = 0.0L;
    for (uint32_t i = 0; i < n; i++) sum += static_cast<long double>(w[i]);

    // All weights zero -> fall back to uniform
    if (sum == 0.0L) {
      for (uint32_t i = 0; i < n; i++) {
        prob[i] = 1.0;
        alias[i] = i;
      }
      return;
    }

    std::vector<long double> scaled(n);
    scaled.reserve(n);
    for (uint32_t i = 0; i < n; i++) {
      scaled[i] =
          (static_cast<long double>(w[i]) * static_cast<long double>(n)) / sum;
    }

    std::vector<uint32_t> small;
    std::vector<uint32_t> large;
    small.reserve(n);
    large.reserve(n);

    for (uint32_t i = 0; i < n; i++) {
      if (scaled[i] < 1.0L) small.push_back(i);
      else large.push_back(i);
    }

    // Build alias table
    while (!small.empty() && !large.empty()) {
      uint32_t s = small.back();
      small.pop_back();
      uint32_t l = large.back();
      large.pop_back();

      // scaled[s] is in (0,1)
      prob[s] = static_cast<double>(scaled[s]);
      alias[s] = l;

      scaled[l] = scaled[l] - (1.0L - scaled[s]);

      // numeric guard
      if (scaled[l] < 1.0L - 1e-18L) small.push_back(l);
      else large.push_back(l);
    }

    // Remaining
    for (uint32_t i : large) {
      prob[i] = 1.0;
      alias[i] = i;
    }
    for (uint32_t i : small) {
      prob[i] = 1.0;
      alias[i] = i;
    }
  }

  template <class URNG>
  inline uint32_t Sample(URNG& rng) {
    uint32_t i = pick_idx(rng);
    double c = pick_coin(rng);
    return (c < prob[i]) ? i : alias[i];
  }
};

#include "gflags/gflags.h"
#include "parlay/sequence.h"
#include "temporal_interval_graph.h"

using Clock = std::chrono::steady_clock;

DEFINE_uint32(n, 200000, "number of vertices");
DEFINE_uint64(m, 1000000, "number of directed edges");
DEFINE_uint32(tmax, 500000, "time domain is [0, tmax-1]");
DEFINE_uint32(max_len, 10000, "maximum interval length");
DEFINE_uint32(seed, 1, "random seed");

DEFINE_uint32(hot_vertex, 0, "vertex id to receive hot edges in generation");
DEFINE_double(hot_frac, 0.3,
              "fraction of edges whose source is hot_vertex during generation");

DEFINE_string(query, "stab", "query type: stab | overlap");
DEFINE_uint32(window, 5000, "for overlap queries: window size");

DEFINE_uint64(q, 2000000, "number of queries (0 => default 100000)");

DEFINE_string(pred, "none", "predicate: none | even_v | v_lt_half | even_info");

// correctness verification
DEFINE_bool(verify, true, "run brute-force verification before timed queries");
DEFINE_uint32(verify_samples, 20000, "number of random queries to verify");
DEFINE_bool(verify_print_mismatch, true,
            "print mismatch examples if verification fails");

// NEW: vertex sampling
DEFINE_string(vsample, "degree",
              "vertex sampling: hot | uniform | degree | mix");
DEFINE_double(
    mix_alpha, 0,
    "in mix mode: probability of uniform sampling (rest uses degree)");
DEFINE_bool(degree_plus_one, true,
            "in degree/mix sampling: use weight = outdeg+1 (true) to give "
            "zero-degree vertices nonzero probability");

static inline uint64_t Mix64(uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}

template <typename Edge>
static inline auto EdgeKey(const Edge& e) {
  return std::make_tuple(e.u, e.v, e.st, e.ed, e.info);
}

template <typename Edge>
static inline bool EdgeLess(const Edge& a, const Edge& b) {
  return EdgeKey(a) < EdgeKey(b);
}

template <typename Edge>
static std::vector<Edge> SortedVec(std::vector<Edge> v) {
  std::sort(v.begin(), v.end(), EdgeLess<Edge>);
  return v;
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  if (FLAGS_n == 0) {
    std::cerr << "--n must be > 0\n";
    return 1;
  }
  if (FLAGS_tmax == 0) {
    std::cerr << "--tmax must be > 0\n";
    return 1;
  }

  using Edge = TemporalIntervalEdge<uint32_t>;

  const uintV n = static_cast<uintV>(FLAGS_n);
  const uint64_t m = FLAGS_m;
  const uintT tmax = static_cast<uintT>(FLAGS_tmax);
  const uintT max_len = static_cast<uintT>(FLAGS_max_len);
  const uintV hot = static_cast<uintV>(
      std::min<uint32_t>(FLAGS_hot_vertex, static_cast<uint32_t>(n - 1)));

  std::mt19937 rng(FLAGS_seed);
  std::uniform_int_distribution<uintV> dist_v(0, n - 1);
  std::uniform_int_distribution<uintT> dist_t(0, tmax - 1);
  std::uniform_int_distribution<uintT> dist_len(0, max_len);
  std::uniform_real_distribution<double> dist_u01(0.0, 1.0);

  // --------- generate edges ----------
  parlay::sequence<Edge> edges;
  edges.reserve(static_cast<size_t>(m));

  auto t_build0 = Clock::now();
  for (uint64_t i = 0; i < m; i++) {
    uintV u = (dist_u01(rng) < FLAGS_hot_frac) ? hot : dist_v(rng);
    uintV v = dist_v(rng);
    uintT st = dist_t(rng);
    uintT ed = st + dist_len(rng);
    if (ed >= tmax) ed = tmax - 1;
    edges.push_back(Edge{u, v, st, ed, static_cast<uint32_t>(i)});
  }

  // Build graph (per-vertex centered interval tree)
  TemporalIntervalGraph<uint32_t> G(n, edges, /*bidirectional=*/false);
  auto t_build1 = Clock::now();
  double build_s = std::chrono::duration<double>(t_build1 - t_build0).count();

  // --------- predicate ----------
  auto pred_none = [](const Edge&) { return true; };
  auto pred_even_v = [](const Edge& e) { return (e.v & 1u) == 0u; };
  auto pred_even_info = [](const Edge& e) { return (e.info & 1u) == 0u; };
  auto pred_v_lt_half = [&](const Edge& e) { return e.v < (n / 2); };

  std::function<bool(const Edge&)> pred_fun;
  if (FLAGS_pred == "none") pred_fun = pred_none;
  else if (FLAGS_pred == "even_v") pred_fun = pred_even_v;
  else if (FLAGS_pred == "even_info") pred_fun = pred_even_info;
  else if (FLAGS_pred == "v_lt_half") pred_fun = pred_v_lt_half;
  else {
    std::cerr << "Unknown --pred=" << FLAGS_pred << ", using none\n";
    pred_fun = pred_none;
  }

  const bool do_stab = (FLAGS_query == "stab");
  const bool do_overlap = (FLAGS_query == "overlap");
  if (!do_stab && !do_overlap) {
    std::cerr << "Unknown --query=" << FLAGS_query << " (use stab|overlap)\n";
    return 1;
  }

  // --------- build a sorted edge array + begin offsets (for fast brute on ANY
  // vertex) ---------- This is ONLY for brute verification (and optional
  // stats); query uses the interval trees in G.
  std::vector<Edge> all_edges_sorted(edges.begin(), edges.end());
  std::sort(all_edges_sorted.begin(), all_edges_sorted.end(),
            [](const Edge& a, const Edge& b) {
              if (a.u != b.u) return a.u < b.u;
              if (a.st != b.st) return a.st < b.st;
              if (a.ed != b.ed) return a.ed < b.ed;
              if (a.v != b.v) return a.v < b.v;
              return a.info < b.info;
            });

  std::vector<size_t> begin(n + 1, 0);
  size_t idx = 0;
  for (uintV u = 0; u < n; u++) {
    while (idx < all_edges_sorted.size() && all_edges_sorted[idx].u < u) idx++;
    begin[u] = idx;
    while (idx < all_edges_sorted.size() && all_edges_sorted[idx].u == u) idx++;
  }
  begin[n] = all_edges_sorted.size();

  std::vector<uint64_t> outdeg(n, 0);
  uint64_t max_deg = 0, sum_deg = 0;
  uint64_t zero_deg = 0;
  for (uintV u = 0; u < n; u++) {
    uint64_t d = static_cast<uint64_t>(begin[u + 1] - begin[u]);
    outdeg[u] = d;
    sum_deg += d;
    if (d == 0) zero_deg++;
    if (d > max_deg) max_deg = d;
  }

  // --------- vertex sampler ----------
  std::uniform_int_distribution<uintV> dist_u_uniform(0, n - 1);

  // weights for degree sampling
  std::vector<uint64_t> weights(n);
  for (uintV u = 0; u < n; u++) {
    uint64_t w = outdeg[u];
    if (FLAGS_degree_plus_one) w += 1;
    weights[u] = w;
  }

  AliasSampler deg_sampler;
  deg_sampler.Build(weights);

  auto sample_degree = [&]() -> uintV {
    return static_cast<uintV>(deg_sampler.Sample(rng));
  };

  auto sample_vertex = [&]() -> uintV {
    if (FLAGS_vsample == "hot") return hot;
    if (FLAGS_vsample == "uniform") return dist_u_uniform(rng);
    if (FLAGS_vsample == "degree") return sample_degree();
    if (FLAGS_vsample == "mix") {
      double x = dist_u01(rng);
      if (x < FLAGS_mix_alpha) return dist_u_uniform(rng);
      return sample_degree();
    }
    return sample_degree();
  };

  // --------- brute helpers ----------
  auto brute_collect = [&](uintV u, uintT a, uintT b) -> std::vector<Edge> {
    std::vector<Edge> out;
    size_t l = begin[u];
    size_t r = begin[u + 1];
    out.reserve((r > l) ? ((r - l) / 8 + 8) : 8);

    if (do_stab) {
      uintT t = a;
      for (size_t i = l; i < r; i++) {
        const auto& e = all_edges_sorted[i];
        if (e.st <= t && t <= e.ed && pred_fun(e)) out.push_back(e);
      }
    } else {
      uintT qs = a, qe = b;
      for (size_t i = l; i < r; i++) {
        const auto& e = all_edges_sorted[i];
        if (e.st <= qe && qs <= e.ed && pred_fun(e)) out.push_back(e);
      }
    }
    return SortedVec(out);
  };

  auto tree_collect = [&](uintV u, uintT a, uintT b) -> std::vector<Edge> {
    std::vector<Edge> out;
    if (do_stab) {
      uintT t = a;
      G.GetNeighborsAt(u, t, pred_fun,
                       [&](const Edge& e) { out.push_back(e); });
    } else {
      uintT qs = a, qe = b;
      G.GetNeighborsIn(u, qs, qe, pred_fun,
                       [&](const Edge& e) { out.push_back(e); });
    }
    return SortedVec(out);
  };

  // --------- correctness verification (random queries over random vertices)
  // ----------
  if (FLAGS_verify) {
    auto t_v0 = Clock::now();
    uint32_t samples = FLAGS_verify_samples;

    for (uint32_t i = 0; i < samples; i++) {
      uintV u = sample_vertex();
      if (do_stab) {
        uintT t = dist_t(rng);
        auto got = tree_collect(u, t, t);
        auto exp = brute_collect(u, t, t);
        if (got != exp) {
          std::cerr << "[VERIFY FAIL] vsample=" << FLAGS_vsample
                    << " query=stab u=" << u << " t=" << t
                    << " outdeg=" << outdeg[u] << " tree=" << got.size()
                    << " brute=" << exp.size() << "\n";
          if (FLAGS_verify_print_mismatch) {
            size_t lim = 10;
            std::cerr << "  tree first " << lim << ":\n";
            for (size_t k = 0; k < std::min(lim, got.size()); k++) {
              const auto& e = got[k];
              std::cerr << "    (u=" << e.u << ", v=" << e.v << ", [" << e.st
                        << "," << e.ed << "], info=" << e.info << ")\n";
            }
            std::cerr << "  brute first " << lim << ":\n";
            for (size_t k = 0; k < std::min(lim, exp.size()); k++) {
              const auto& e = exp[k];
              std::cerr << "    (u=" << e.u << ", v=" << e.v << ", [" << e.st
                        << "," << e.ed << "], info=" << e.info << ")\n";
            }
          }
          return 2;
        }
      } else {
        uintT qs = dist_t(rng);
        uintT qe = qs + static_cast<uintT>(FLAGS_window);
        if (qe >= tmax) qe = tmax - 1;

        auto got = tree_collect(u, qs, qe);
        auto exp = brute_collect(u, qs, qe);
        if (got != exp) {
          std::cerr << "[VERIFY FAIL] vsample=" << FLAGS_vsample
                    << " query=overlap u=" << u << " qs=" << qs << " qe=" << qe
                    << " outdeg=" << outdeg[u] << " tree=" << got.size()
                    << " brute=" << exp.size() << "\n";
          if (FLAGS_verify_print_mismatch) {
            size_t lim = 10;
            std::cerr << "  tree first " << lim << ":\n";
            for (size_t k = 0; k < std::min(lim, got.size()); k++) {
              const auto& e = got[k];
              std::cerr << "    (u=" << e.u << ", v=" << e.v << ", [" << e.st
                        << "," << e.ed << "], info=" << e.info << ")\n";
            }
            std::cerr << "  brute first " << lim << ":\n";
            for (size_t k = 0; k < std::min(lim, exp.size()); k++) {
              const auto& e = exp[k];
              std::cerr << "    (u=" << e.u << ", v=" << e.v << ", [" << e.st
                        << "," << e.ed << "], info=" << e.info << ")\n";
            }
          }
          return 2;
        }
      }
    }

    auto t_v1 = Clock::now();
    double verify_s = std::chrono::duration<double>(t_v1 - t_v0).count();
    std::cout << "[verify] OK samples=" << samples
              << " vsample=" << FLAGS_vsample
              << " deg_plus_one=" << (FLAGS_degree_plus_one ? "true" : "false")
              << " time_s=" << verify_s << "\n";
  }

  // --------- timed stress queries ----------
  uint64_t num_q = 0;
  uint64_t total_hits = 0;
  uint64_t checksum = 0;

  auto run_one = [&](uintV u, uintT a, uintT b) {
    uint64_t local = 1469598103934665603ULL;
    uint64_t hits = 0;

    if (do_stab) {
      uintT t = a;
      G.GetNeighborsAt(u, t, pred_fun, [&](const Edge& e) {
        hits++;
        local ^=
            Mix64(static_cast<uint64_t>(u) + (static_cast<uint64_t>(e.v) << 1) +
                  (static_cast<uint64_t>(e.st) << 21) +
                  (static_cast<uint64_t>(e.ed) << 42) + e.info);
        local *= 1099511628211ULL;
      });
    } else {
      uintT qs = a, qe = b;
      G.GetNeighborsIn(u, qs, qe, pred_fun, [&](const Edge& e) {
        hits++;
        local ^=
            Mix64(static_cast<uint64_t>(u) + (static_cast<uint64_t>(e.v) << 1) +
                  (static_cast<uint64_t>(e.st) << 21) +
                  (static_cast<uint64_t>(e.ed) << 42) + e.info);
        local *= 1099511628211ULL;
      });
    }

    num_q++;
    total_hits += hits;
    checksum ^= Mix64(local + hits * 1315423911ULL + num_q);
  };

  // warmup
  for (int i = 0; i < 200; i++) {
    uintV u = sample_vertex();
    if (do_stab) {
      uintT t = dist_t(rng);
      run_one(u, t, t);
    } else {
      uintT qs = dist_t(rng);
      uintT qe = qs + static_cast<uintT>(FLAGS_window);
      if (qe >= tmax) qe = tmax - 1;
      run_one(u, qs, qe);
    }
  }

  num_q = 0;
  total_hits = 0;
  checksum = 0;

  auto t_q0 = Clock::now();

  uint64_t target = FLAGS_q ? FLAGS_q : 100000;
  for (uint64_t i = 0; i < target; i++) {
    uintV u = sample_vertex();
    if (do_stab) {
      uintT t = dist_t(rng);
      run_one(u, t, t);
    } else {
      uintT qs = dist_t(rng);
      uintT qe = qs + static_cast<uintT>(FLAGS_window);
      if (qe >= tmax) qe = tmax - 1;
      run_one(u, qs, qe);
    }
  }

  auto t_q1 = Clock::now();
  double query_s = std::chrono::duration<double>(t_q1 - t_q0).count();
  double qps = (query_s > 0) ? (static_cast<double>(num_q) / query_s) : 0.0;
  double avg_hits =
      (num_q > 0) ? (static_cast<double>(total_hits) / num_q) : 0.0;
  double edges_per_s =
      (query_s > 0) ? (static_cast<double>(total_hits) / query_s) : 0.0;

  std::cout << "[interval_graph_stress]\n";
  std::cout << "n=" << n << " m=" << m << " tmax=" << tmax
            << " max_len=" << max_len << " hot_vertex=" << hot
            << " hot_frac=" << FLAGS_hot_frac << "\n";
  std::cout << "build_time_s=" << build_s << "\n";
  std::cout << "stats: sum_deg=" << sum_deg << " max_deg=" << max_deg
            << " zero_deg=" << zero_deg << "\n";
  std::cout << "vsample=" << FLAGS_vsample << " mix_alpha=" << FLAGS_mix_alpha
            << " degree_plus_one=" << (FLAGS_degree_plus_one ? "true" : "false")
            << "\n";
  std::cout << "query=" << FLAGS_query << " pred=" << FLAGS_pred
            << " verify=" << (FLAGS_verify ? "true" : "false")
            << " verify_samples=" << FLAGS_verify_samples << " q=" << FLAGS_q
            << " window=" << FLAGS_window << "\n";
  std::cout << "query_time_s=" << query_s << " num_q=" << num_q
            << " qps=" << qps << " avg_hits=" << avg_hits
            << " edges_per_s=" << edges_per_s << " checksum=" << checksum
            << "\n";

  return 0;
}
