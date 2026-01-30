#include "kcore_otf.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <limits>
#include <queue>
#include <vector>

#include "include/graph.h"
#include "include/temporal_graph.h"
#include "parlay/internal/get_time.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

using namespace std;
using namespace parlay;

constexpr int NUM_ROUND = 3;
constexpr uintT kMaxBinTimestamp = 10000;

template <typename W = int>
std::pair<uintV, parlay::sequence<TemporalEdge<W, uintT>>>
ReadTemporalGraphFromTxtFlexible(const std::string& filename) {
  std::ifstream ifs(filename);
  if (!ifs.is_open()) {
    std::cerr << "Error: Cannot open file " << filename << std::endl;
    abort();
  }
  parlay::sequence<TemporalEdge<W, uintT>> edges;
  uintV n = 0;
  std::string line;
  while (std::getline(ifs, line)) {
    if (line.empty()) {
      continue;
    }
    char first = line[0];
    if (first == '#' || first == '%' || first == 'c' || first == 'p') {
      continue;
    }
    std::stringstream ss(line);
    uint64_t u_raw = 0;
    uint64_t v_raw = 0;
    uint64_t t_raw = 0;
    if (!(ss >> u_raw >> v_raw >> t_raw)) {
      continue;
    }
    uintV u = static_cast<uintV>(u_raw);
    uintV v = static_cast<uintV>(v_raw);
    uintT t = static_cast<uintT>(t_raw);
    edges.push_back({u, v, 1, t});
    uintV max_uv = (u > v) ? u : v;
    if (max_uv + 1 > n) {
      n = max_uv + 1;
    }
  }
  parlay::sort_inplace(edges, [](const auto& a, const auto& b) {
    return a.temporal_info < b.temporal_info;
  });
  return {n, std::move(edges)};
}

template <typename W = int>
std::pair<uintV, parlay::sequence<TemporalEdge<W, uintT>>>
ReadTemporalGraphFromBin(const std::string& filename) {
  Graph<uint32_t, uint64_t, Empty> graph;
  graph.read_binary_format(filename.c_str());
  auto edges = parlay::sequence<TemporalEdge<W, uintT>>::uninitialized(graph.m);
  parlay::parallel_for(0, graph.n, [&](size_t u) {
    for (auto i = graph.offsets[u]; i < graph.offsets[u + 1]; ++i) {
      uintT t =
          parlay::hash32(static_cast<uint32_t>(i)) % (kMaxBinTimestamp + 1);
      edges[i] = {static_cast<uintV>(u), static_cast<uintV>(graph.edges[i].v),
                  1, t};
    }
  });
  parlay::sort_inplace(edges, [](const auto& a, const auto& b) {
    return a.temporal_info < b.temporal_info;
  });
  return {static_cast<uintV>(graph.n), std::move(edges)};
}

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
    fprintf(
        stderr,
        "Usage: %s [-i input_file] [-s start_time] [-e end_time] [-b] [-v]\n"
        "Options:\n"
        "\t-i,\tinput file path\n"
        "\t-s,\tstart time for temporal window\n"
        "\t-e,\tend time for temporal window\n"
        "\t-b,\tread bin graph and assign random timestamps\n"
        "\t-v,\tverify result\n",
        argv[0]);
    exit(EXIT_FAILURE);
  }
  char c;
  bool verify = false;
  bool read_bin = false;
  char const* input_path = nullptr;
  uintT start_time = 0;
  uintT end_time = std::numeric_limits<uintT>::max();
  while ((c = getopt(argc, argv, "i:s:e:vb")) != -1) {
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
      case 'b':
        read_bin = true;
        break;
      case 'v':
        verify = true;
        break;
    }
  }

  printf("Reading graph...\n");
  auto [n, temporal_edges] = read_bin ? ReadTemporalGraphFromBin(input_path)
                                      : ReadTemporalGraphFromTxtFlexible(
                                            input_path);
  parlay::sequence<std::pair<uintV, uintV>> undirected_pairs;
  undirected_pairs.reserve(temporal_edges.size());
  for (const auto& e : temporal_edges) {
    if (e.temporal_info < start_time || e.temporal_info > end_time) {
      continue;
    }
    uintV a = std::min(e.u, e.v);
    uintV b = std::max(e.u, e.v);
    if (a == b) {
      continue;
    }
    undirected_pairs.push_back({a, b});
  }
  parlay::sort_inplace(undirected_pairs);
  auto is_unique =
      parlay::delayed_seq<bool>(undirected_pairs.size(), [&](size_t i) {
        return i == 0 || undirected_pairs[i] != undirected_pairs[i - 1];
      });
  undirected_pairs = parlay::pack(undirected_pairs, is_unique);
  parlay::sequence<TemporalTimestampEdge<int>> sym_edges;
  sym_edges.reserve(undirected_pairs.size() * 2);
  for (const auto& p : undirected_pairs) {
    sym_edges.push_back({p.first, p.second, 1, start_time});
    sym_edges.push_back({p.second, p.first, 1, start_time});
  }
  TemporalTimestampGraph<int> G(n, sym_edges);

  printf("Time window: [%u, %u]\n", start_time, end_time);
  uintV max_degree = 0;
  for (uintV u = 0; u < G.num_vertices(); ++u) {
    auto edges = G.GetEdges(u, [&](const auto& e) {
      return e.temporal_info >= start_time && e.temporal_info <= end_time;
    });
    if (edges.size() > max_degree) {
      max_degree = edges.size();
    }
  }
  printf("Max out-degree in window: %u\n", max_degree);
  KCoreOTF solver(G, start_time, end_time);
  run(solver, G, start_time, end_time, verify);

  return 0;
}
