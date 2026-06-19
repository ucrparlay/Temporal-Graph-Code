// kcore_align.cpp
// -----------------------------------------------------------------------------
// Cross-validation tool: run a PLAIN k-core on exactly the same graph the
// project benchmark sees, so KTFC's port (our_graph_io.h) can be checked
// against benchmark/algorithms/static/static_kcore.cpp.
//
// It reproduces the benchmark's k-core semantics (see algorithms/algo/kcore.h
// and ExtractStaticGraph):
//   * project every temporal edge (u, v, t) with ts_start <= t <= ts_end onto a
//     single undirected SIMPLE edge (u, v) -- multi-edges between a pair at
//     different timestamps collapse to one;
//   * degree = number of distinct neighbours (each (u, v) pair counts once);
//   * largest_core = max core number = degeneracy of that simple graph.
//
// This is also exactly KTFC's degenerate (k, t=1, f=0) case over the full time
// range, so a match here means "KTFC reads our graph correctly".
//
// Build:   make kcore_align        (or g++ -O3 -std=c++17 kcore_align.cpp -o kcore_align)
// Usage:   ./kcore_align --input=<graph.bin> [--ts_start=S --ts_end=E]
//                        [--k=K [--print_core]]
//          (path resolution / format detection identical to the other KTFC
//           binaries -- see our_graph_io.h; honours $KTFC_DATA_DIR/$KTFC_FORMAT)
//
// Output (greppable, mirrors the benchmark's lines):
//   [kcore_align] input=... ts_window=[S,E]
//   [kcore_align] n=<distinct vertices> undirected_simple_edges=<m>
//   [kcore_align] largest_core=<K>
//   [kcore_align] k=<K> kcore_size=<M>           (only with --k)
//   ...raw vertex ids of the k-core, one per line (only with --print_core)
//
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "our_graph_io.h"

// --- tiny CLI parsing (subset of the benchmark's gflags spelling) -----------

static std::string g_input;
static long long g_ts_start = LLONG_MIN;
static long long g_ts_end = LLONG_MAX;
static long long g_k = -1;        // -1 => don't run a fixed-k query
static bool g_print_core = false;
static bool g_drop_self_loops = false;  // benchmark keeps self-loops; match it.

static bool starts_with(const char* s, const char* p) {
  return std::strncmp(s, p, std::strlen(p)) == 0;
}

static void parse_args(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const char* a = argv[i];
    if (starts_with(a, "--input="))
      g_input = a + 8;
    else if (starts_with(a, "--ts_start="))
      g_ts_start = std::atoll(a + 11);
    else if (starts_with(a, "--ts_end="))
      g_ts_end = std::atoll(a + 9);
    else if (starts_with(a, "--k="))
      g_k = std::atoll(a + 4);
    else if (std::strcmp(a, "--print_core") == 0)
      g_print_core = true;
    else if (std::strcmp(a, "--drop_self_loops") == 0)
      g_drop_self_loops = true;
    else if (a[0] != '-' && g_input.empty())
      g_input = a;  // allow a bare positional path
    else {
      std::fprintf(stderr, "[kcore_align] ignoring unknown arg: %s\n", a);
    }
  }
}

int main(int argc, char** argv) {
  parse_args(argc, argv);
  if (g_input.empty()) {
    std::fprintf(stderr,
                 "usage: %s --input=<graph.bin> [--ts_start=S --ts_end=E] "
                 "[--k=K [--print_core]]\n",
                 argv[0]);
    return 1;
  }

  // 1) Read raw temporal edges (no row cap: we want the whole graph, exactly
  //    like the benchmark; this tool uses std::vector, not KTFC's fixed arrays).
  std::vector<ourio::RawEdge> raw = ourio::ReadTemporalEdges(g_input);

  // 2) Window filter + collect the distinct vertex set (for compaction). We
  //    keep ORIGINAL ids so the printed k-core matches the benchmark's ids.
  std::vector<long long> verts;
  verts.reserve(raw.size() * 2);
  size_t in_window = 0;
  for (const auto& e : raw) {
    if (e.t < g_ts_start || e.t > g_ts_end) continue;
    if (g_drop_self_loops && e.u == e.v) continue;
    verts.push_back(e.u);
    verts.push_back(e.v);
    ++in_window;
  }
  std::sort(verts.begin(), verts.end());
  verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
  const int n = (int)verts.size();

  auto cid = [&](long long raw_id) -> int {
    return (int)(std::lower_bound(verts.begin(), verts.end(), raw_id) -
                 verts.begin());
  };

  std::fprintf(stdout, "[kcore_align] input=%s ts_window=[%lld,%lld]\n",
               g_input.c_str(), g_ts_start, g_ts_end);

  if (n == 0) {
    std::fprintf(stdout,
                 "[kcore_align] n=0 undirected_simple_edges=0\n"
                 "[kcore_align] largest_core=0\n");
    if (g_k >= 0)
      std::fprintf(stdout, "[kcore_align] k=%lld kcore_size=0\n", g_k);
    return 0;
  }

  // 3) Canonical undirected simple edges (collapse multi-edges).
  std::vector<std::pair<int, int>> edges;
  edges.reserve(in_window);
  for (const auto& e : raw) {
    if (e.t < g_ts_start || e.t > g_ts_end) continue;
    if (g_drop_self_loops && e.u == e.v) continue;
    int a = cid(e.u), b = cid(e.v);
    if (a > b) std::swap(a, b);
    edges.emplace_back(a, b);
  }
  std::sort(edges.begin(), edges.end());
  edges.erase(std::unique(edges.begin(), edges.end()), edges.end());

  // 4) Build degrees + CSR adjacency (symmetric; a self-loop a==b contributes
  //    one self-neighbour, matching the benchmark's degree counting).
  std::vector<int> deg(n, 0);
  for (const auto& pr : edges) {
    if (pr.first == pr.second) {
      deg[pr.first] += 1;
    } else {
      deg[pr.first] += 1;
      deg[pr.second] += 1;
    }
  }
  std::vector<long long> off(n + 1, 0);
  for (int v = 0; v < n; ++v) off[v + 1] = off[v] + deg[v];
  std::vector<int> adj(off[n]);
  std::vector<long long> cur(off.begin(), off.end() - 1);  // write cursors
  for (const auto& pr : edges) {
    int a = pr.first, b = pr.second;
    if (a == b) {
      adj[cur[a]++] = b;
    } else {
      adj[cur[a]++] = b;
      adj[cur[b]++] = a;
    }
  }

  const long long m_simple = (long long)edges.size();
  std::fprintf(stdout,
               "[kcore_align] n=%d undirected_simple_edges=%lld\n", n, m_simple);

  // 5) Core decomposition (Batagelj-Zaversnik bin-sort peeling). core[v] = the
  //    largest k such that v belongs to the k-core; max over v = degeneracy.
  std::vector<int> core(deg);  // working degrees; becomes core numbers
  int md = 0;
  for (int v = 0; v < n; ++v) md = std::max(md, core[v]);

  std::vector<int> bin(md + 2, 0);
  for (int v = 0; v < n; ++v) ++bin[core[v]];
  int start = 0;
  for (int d = 0; d <= md; ++d) {
    int num = bin[d];
    bin[d] = start;
    start += num;
  }
  std::vector<int> pos(n), vert(n);
  for (int v = 0; v < n; ++v) {
    pos[v] = bin[core[v]];
    vert[pos[v]] = v;
    ++bin[core[v]];
  }
  for (int d = md; d >= 1; --d) bin[d] = bin[d - 1];
  bin[0] = 0;

  int largest_core = 0;
  for (int i = 0; i < n; ++i) {
    int v = vert[i];
    largest_core = std::max(largest_core, core[v]);
    for (long long e = off[v]; e < off[v + 1]; ++e) {
      int u = adj[e];
      if (u == v) continue;  // self-loop: never peels a neighbour
      if (core[u] > core[v]) {
        int du = core[u], pu = pos[u];
        int pw = bin[du], w = vert[pw];
        if (u != w) {
          vert[pu] = w;
          vert[pw] = u;
          pos[w] = pu;
          pos[u] = pw;
        }
        ++bin[du];
        --core[u];
      }
    }
  }

  std::fprintf(stdout, "[kcore_align] largest_core=%d\n", largest_core);

  // 6) Optional fixed-k query: the k-core is exactly {v : core[v] >= k}.
  if (g_k >= 0) {
    long long kcore_size = 0;
    for (int v = 0; v < n; ++v)
      if (core[v] >= g_k) ++kcore_size;
    std::fprintf(stdout, "[kcore_align] k=%lld kcore_size=%lld\n", g_k,
                 kcore_size);
    if (g_print_core) {
      // Print ORIGINAL vertex ids, ascending -- directly diffable against
      // historical_kcore_baseline --print_core.
      for (int v = 0; v < n; ++v)
        if (core[v] >= g_k) std::printf("%lld\n", verts[v]);
    }
  }

  return 0;
}
