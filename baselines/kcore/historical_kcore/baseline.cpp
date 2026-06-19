// Baseline online historical k-core query.
//
// Reference:
//   Michael Yu, Dong Wen, Lu Qin, Ying Zhang, Wenjie Zhang, Xuemin Lin.
//   "On Querying Historical K-Cores."
//   PVLDB 14(11): 2033-2045, 2021.
//
// Problem:
//   Given a temporal graph G where each temporal edge is a triple (u, v, t),
//   a query window [ts, te] and an integer k, return the k-core of the
//   projected (snapshot) graph G[ts, te].
//
// Projected graph G[ts, te]:
//   Take every temporal edge (u, v, t) with ts <= t <= te and treat it as an
//   undirected edge (u, v). Multiple temporal edges between the same pair of
//   endpoints at different timestamps are merged into a single unlabeled
//   undirected edge (a simple graph), exactly as in the paper.
//
// k-core:
//   The maximal subgraph in which every vertex has degree >= k. (Connectivity
//   is NOT required; the k-core may be disconnected.)
//
// This is the plain online baseline: build the projection, then run standard
// degree peeling for the queried k. No index, no time-window pruning, no
// precomputation, and the peeling itself is a straightforward serial loop.
//
// Data IO follows the project benchmark convention (benchmark/algorithms/
// bench_common.h): the same gflags (--input, --format, --ts_start, --ts_end,
// --bidirectional, ...) and the same graph loader (LoadTimestampGraph), so
// this baseline consumes exactly the same datasets as the benchmark binaries.
//
// Build, either:
//   * CMake target (from repo root):
//       cmake -S . -B build && \
//           cmake --build build --target historical_kcore_baseline
//   * or the local Makefile (after gflags has been built once by CMake):
//       make            # in this directory
// Run:
//   ./historical_kcore_baseline --input=graph.txt --format=txt \
//       --ts_start=0 --ts_end=100 --k=3 --bidirectional=true

#include <algorithm>
#include <iostream>
#include <vector>

#include "algorithms/bench_common.h"

// k for the historical k-core query. bench_common.h supplies --input,
// --format, --ts_start[/_seq], --ts_end[/_seq], --bidirectional, --rounds, ...
DEFINE_uint32(k, 1, "k for the historical k-core query (k-core threshold)");
DEFINE_bool(print_core, false,
            "if true, print the sorted vertex ids of the k-core to stdout");

// Build the projected simple graph G[ts, te] as deduplicated adjacency lists.
// adj[u] holds the distinct neighbours of u among temporal edges inside the
// window. With --bidirectional=true the graph is symmetric, as k-core expects.
static std::vector<std::vector<uintV>> BuildProjection(
    const TGraph& G, const std::vector<Pred>& preds) {
  uintV n = G.num_vertices();
  std::vector<std::vector<uintV>> adj(n);
  for (uintV u = 0; u < n; u++) {
    auto edges = G.get_edges(u, preds);
    std::vector<uintV>& nbrs = adj[u];
    nbrs.reserve(edges.size());
    for (const auto& e : edges) {
      if (e.v != u) nbrs.push_back(e.v);  // drop self-loops
    }
    std::sort(nbrs.begin(), nbrs.end());
    nbrs.erase(std::unique(nbrs.begin(), nbrs.end()), nbrs.end());
  }
  return adj;
}

// Standard k-core peeling on the projected graph: repeatedly remove every
// vertex whose current degree is < k. Returns the surviving vertex set (the
// k-core), sorted ascending.
static std::vector<uintV> KCore(const std::vector<std::vector<uintV>>& adj,
                                uint32_t k) {
  size_t n = adj.size();
  std::vector<int> deg(n);
  std::vector<char> removed(n, 0);
  std::vector<uintV> queue;  // vertices waiting to be peeled

  for (size_t u = 0; u < n; u++) {
    deg[u] = static_cast<int>(adj[u].size());
    if (deg[u] < static_cast<int>(k)) queue.push_back(static_cast<uintV>(u));
  }

  while (!queue.empty()) {
    uintV u = queue.back();
    queue.pop_back();
    if (removed[u]) continue;
    removed[u] = 1;
    for (uintV w : adj[u]) {
      if (removed[w]) continue;
      if (--deg[w] < static_cast<int>(k)) queue.push_back(w);
    }
  }

  std::vector<uintV> core;
  for (size_t u = 0; u < n; u++) {
    if (!removed[u]) core.push_back(static_cast<uintV>(u));
  }
  return core;
}

static void RunWindow(const TGraph& G, uint32_t ts, uint32_t te, uint32_t k) {
  auto preds = MakeWindowPredicates(ts, te);

  std::cout << "[historical_kcore_baseline] ts_window=[" << ts << "," << te
            << "] k=" << k
            << " bidirectional=" << (FLAGS_bidirectional ? "true" : "false")
            << " rounds=" << FLAGS_rounds << "\n";
  if (!FLAGS_bidirectional) {
    std::cerr << "[historical_kcore_baseline] Warning: k-core assumes a "
                 "symmetric graph. Consider --bidirectional=true.\n";
  }

  RunWarmup("[historical_kcore_baseline]", [&]() {
    auto adj = BuildProjection(G, preds);
    return KCore(adj, k).size();
  });

  double total_time = 0.0;
  std::vector<uintV> last_core;
  for (uint32_t r = 0; r < FLAGS_rounds; r++) {
    auto t0 = Clock::now();
    auto adj = BuildProjection(G, preds);
    auto core = KCore(adj, k);
    auto t1 = Clock::now();
    double elapsed = SecondsSince(t0, t1);
    total_time += elapsed;
    last_core = std::move(core);
    std::cout << "[historical_kcore_baseline] round=" << r
              << " kcore_size=" << last_core.size()
              << " time_s=" << elapsed << "\n";
  }

  double avg = (FLAGS_rounds > 0) ? (total_time / FLAGS_rounds) : 0.0;
  std::cout << "[historical_kcore_baseline] avg_time_s=" << avg
            << " kcore_size=" << last_core.size() << "\n";

  if (FLAGS_print_core) {
    for (uintV v : last_core) std::cout << v << "\n";
  }
}

int main(int argc, char** argv) {
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  std::cout << "[historical_kcore_baseline] Loading graph...\n";
  auto t_load0 = Clock::now();
  TGraph G = LoadTimestampGraph();
  auto t_load1 = Clock::now();
  std::cout << "[historical_kcore_baseline] n=" << G.num_vertices()
            << " m=" << G.num_edges()
            << " load_s=" << SecondsSince(t_load0, t_load1) << "\n";

  // Honour --ts_start_seq/--ts_end_seq for batch queries; falls back to the
  // single [--ts_start, --ts_end] window otherwise.
  auto windows = GetTimeWindowsFromFlags();
  for (const auto& w : windows) {
    RunWindow(G, w.start, w.end, FLAGS_k);
  }
  return 0;
}
