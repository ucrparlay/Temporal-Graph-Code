#ifndef CSR_H_
#define CSR_H_

#include "debug.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "types.h"

template <typename Edge>
class CSR {
 public:
  CSR(uintV n, const parlay::sequence<Edge>& edges) : n(n), edges(edges) {
    Build();
    // debug(offset);
    // debug(edges);
  }

  parlay::sequence<Edge> GetEdges(uintV u) const {
    parlay::sequence<Edge> res(offset[u + 1] - offset[u]);
    parlay::copy(edges.cut(offset[u], offset[u + 1]), res);
    return res;
  }

 private:
  uintV n;
  parlay::sequence<uintV> offset;
  parlay::sequence<Edge> edges;

  void Build() {
    offset.resize(n + 1);
    parlay::sort_inplace(edges, [](const Edge& a, const Edge& b) {
      return a.u < b.u || (a.u == b.u && a.temporal_info < b.temporal_info);
    });
    parlay::parallel_for(0, edges.size() + 1, [&](size_t i) {
      size_t l = 0, r = 0;
      if (i == edges.size()) {
        l = edges[i - 1].u + 1;
        r = n + 1;
      } else if (i == 0) {
        l = 0;
        r = edges[i].u + 1;
      } else if (edges[i].u != edges[i - 1].u) {
        l = edges[i - 1].u + 1;
        r = edges[i].u + 1;
      } else {
        return;
      }
      parlay::parallel_for(l, r, [&](size_t j) { offset[j] = i; });
    });
  }
};

#endif  // CSR_H_
