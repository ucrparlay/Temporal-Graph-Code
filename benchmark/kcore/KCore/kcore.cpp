#include "kcore.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <queue>
#include <vector>

#include "include/graph.h"
#include "include/temporal_graph.h"
#include "parlay/internal/get_time.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

constexpr int NUM_ROUND = 3;

template <class TemporalGraph, class NodeId = uintV>
void verifier(const TemporalGraph& G, uintT start_time, uintT end_time,
              const sequence<NodeId>& act_core) {
  internal::timer t;
  size_t n = G.num_vertices();
  sequence<NodeId> exp_core(n);
  sequence<sequence<NodeId>> buckets(n + 1);
  for (size_t i = 0; i < n; i++) {
    auto edges = G.GetEdges(i, [&](const auto& e) {
      return e.temporal_info >= start_time && e.temporal_info <= end_time;
    });
    exp_core[i] = edges.size();
    buckets[exp_core[i]].push_back(i);
  }
  NodeId max_core = 0;
  for (NodeId i = 1; i <= n; i++) {
    for (size_t _ = 0; _ < buckets[i].size(); _++) {
      auto u = buckets[i][_];
      if (exp_core[u] == i) {
        max_core = max(max_core, i);
        auto edges = G.GetEdges(u, [&](const auto& e) {
          return e.temporal_info >= start_time && e.temporal_info <= end_time;
        });
        for (const auto& edge : edges) {
          NodeId v = edge.v;
          if (exp_core[v] > i) {
            exp_core[v]--;
            buckets[exp_core[v]].push_back(v);
          }
        }
      }
    }
  }
  t.stop();
  printf("Sequential KCore running time: %f\n", t.total_time());
  ofstream ofs("kcore.tsv", ios_base::app);
  ofs << t.total_time() << '\t';
  ofs.close();

  for (size_t i = 0; i < n; i++) {
    if (exp_core[i] != act_core[i]) {
      printf("exp_core[%zu]: %u while act_core[%zu]: %u\n", i, exp_core[i], i,
             act_core[i]);
    }
    assert(exp_core[i] == act_core[i]);
  }
}

template <class Algo, class Graph>
void run(Algo& algo, const Graph& G, uintT start_time, uintT end_time,
         bool verify) {
  double total_time = 0;
  using NodeId = uintV;
  sequence<NodeId> coreness;
  for (int i = 0; i <= NUM_ROUND; i++) {
    internal::timer t;
    coreness = algo.kcore();
    t.stop();
    if (i == 0) {
      printf("Warmup Round: %f\n", t.total_time());
    } else {
      printf("Round %d: %f\n", i, t.total_time());
      total_time += t.total_time();
    }
  }
  double average_time = total_time / NUM_ROUND;
  printf("Average time: %f\n", average_time);
  printf("Max coreness: %u\n", reduce(coreness, maxm<NodeId>()));

  if (verify) {
    printf("Running verifier...\n");
    internal::timer t;
    auto coreness = algo.kcore();
    t.stop();
    verifier(G, start_time, end_time, coreness);
  }

  ofstream ofs("kcore.tsv", ios_base::app);
  ofs << average_time << '\n';
  ofs.close();
  printf("\n");
}

int main(int argc, char* argv[]) {
  if (argc == 1) {
    fprintf(stderr,
            "Usage: %s [-i input_file] [-s start_time] [-e end_time] [-v]\n"
            "Options:\n"
            "\t-i,\tinput file path\n"
            "\t-s,\tstart time for temporal window\n"
            "\t-e,\tend time for temporal window\n"
            "\t-v,\tverify result\n",
            argv[0]);
    exit(EXIT_FAILURE);
  }
  char c;
  bool verify = false;
  char const* input_path = nullptr;
  uintT start_time = 0;
  uintT end_time = std::numeric_limits<uintT>::max();
  while ((c = getopt(argc, argv, "i:s:e:v")) != -1) {
    switch (c) {
      case 'i':
        input_path = optarg;
        break;
      case 's':
        start_time = static_cast<uintT>(strtoul(optarg, nullptr, 10));
        break;
      case 'e':
        end_time = static_cast<uintT>(strtoul(optarg, nullptr, 10));
        break;
      case 'v':
        verify = true;
        break;
    }
  }

  printf("Reading graph...\n");
  Graph<> base_graph;
  base_graph.read_graph(input_path);

  uintT max_timestamp = end_time;
  if (max_timestamp == std::numeric_limits<uintT>::max()) {
    max_timestamp = 10000;
  }
  auto temporal_edges = convert_to_temporal_graph(base_graph, max_timestamp, 0);
  TemporalTimestampGraph<int> G(base_graph.n, temporal_edges);

  printf("Running on %s: |V|=%u, |E|=%u, num_round=%d\n", input_path,
         G.num_vertices(), G.num_edges(), NUM_ROUND);
  printf("Time window: [%u, %u]\n", start_time, end_time);

  KCore solver(G, start_time, end_time);
  run(solver, G, start_time, end_time, verify);
  return 0;
}
