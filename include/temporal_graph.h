#ifndef TEMPORAL_GRAPH_H_

#define TEMPORAL_GRAPH_H_



#include <algorithm>

#include <fstream>

#include <string>

#include <type_traits>

#include <utility>

#include <vector>



#include "csr.h"

#include "interval_tree.h"

#include "blocked_cpam_container.h"

#include "parlay/primitives.h"

#include "parlay/sequence.h"

#include "predicate.h"

#include "temporal_edge.h"

#include "types.h"



using VertexSet = parlay::sequence<uintV>;

template <typename Edge>

using EdgeSet = parlay::sequence<Edge>;



namespace detail {



// ---- detection helpers ----

template <class C, class Edge, class = void>

struct has_get_edges_ref : std::false_type {};

template <class C, class Edge>

struct has_get_edges_ref<C, Edge,

    std::void_t<decltype(std::declval<const C&>().get_edges_ref(std::declval<uintV>()))>>

    : std::true_type {};



template <class C, class Pred, class = void>

struct has_query : std::false_type {};

template <class C, class Pred>

struct has_query<C, Pred,

    std::void_t<decltype(std::declval<const C&>().query(std::declval<uintV>(),

                                                       std::declval<const std::vector<Pred>&>()))>>

    : std::true_type {};



template <class C, class Pred, class = void>

struct has_num_neighbors : std::false_type {};

template <class C, class Pred>

struct has_num_neighbors<C, Pred,

    std::void_t<decltype(std::declval<const C&>().num_neighbors(

        std::declval<uintV>(), std::declval<const std::vector<Pred>&>()))>>

    : std::true_type {};



template <class C, class Pred, class Edge, class = void>

struct has_for_each : std::false_type {};

template <class C, class Pred, class Edge>

struct has_for_each<C, Pred, Edge,

    std::void_t<decltype(std::declval<const C&>().for_each(

        std::declval<uintV>(),

        std::declval<const std::vector<Pred>&>(),

        std::declval<void(*)(const Edge&)>()))>>

    : std::true_type {};



template <class C, class = void>

struct has_supported_predicates : std::false_type {};

template <class C>

struct has_supported_predicates<C,

    std::void_t<decltype(std::declval<const C&>().supported_predicates())>>

    : std::true_type {};



template <class C, class = void>

struct has_read_pbbs : std::false_type {};

template <class C>

struct has_read_pbbs<C,

    std::void_t<decltype(std::declval<C&>().ReadFromPbbsFile(std::declval<const std::string&>()))>>

    : std::true_type {};



template <class C, class = void>

struct has_num_vertices : std::false_type {};

template <class C>

struct has_num_vertices<C,

    std::void_t<decltype(std::declval<const C&>().num_vertices())>>

    : std::true_type {};



    template <class C, class = void>

struct has_extract_cover_dense : std::false_type {};



template <class C>

struct has_extract_cover_dense<

    C,

    std::void_t<decltype(

        std::declval<const C&>().extract_cover_dense(

            std::declval<uintT>(),

            std::declval<parlay::sequence<size_t>&>(),

            std::declval<parlay::sequence<uintV>&>()))>>

    : std::true_type {};

// Detect a container's zero-copy indexed raw edge traversal.
template <class C, class = void>
struct has_raw_edge_indexed : std::false_type {};

template <class C>
struct has_raw_edge_indexed<C, std::void_t<decltype(
    std::declval<const C&>().parallel_for_each_raw_edge_indexed(
        std::declval<uintV>(),
        std::declval<size_t>(),
        std::declval<void(*)(size_t, const typename C::Edge&)>()))>>
    : std::true_type {};

}  // namespace detail



template <typename Weight, typename TemporalInfo,

          typename Container = CSR<Weight, TemporalInfo>>

class TemporalGraph {

 public:

  using Edge = TemporalEdge<Weight, TemporalInfo>;

  using Predicate = TemporalPredicate<TemporalInfo, Edge>;

  using PredicateKind = typename Predicate::Kind;



  explicit TemporalGraph(uintV n) : n_(n), container_(n) {}



  TemporalGraph(uintV n, const EdgeSet<Edge>& edges) : n_(n), container_(n) {

    container_.init(edges);

  }



  uintV num_vertices() const { return n_; }



  size_t num_edges() const { return container_.num_edges(); }



  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {

    if constexpr (detail::has_num_neighbors<Container, Predicate>::value) {

      return container_.num_neighbors(u, predicates);

    } else {

      // fallback: count by filtering

      return get_edges(u, predicates).size();

    }

  }



  EdgeSet<Edge> get_edges(uintV u, const std::vector<Predicate>& predicates) const {

    if constexpr (detail::has_query<Container, Predicate>::value) {

      return container_.query(u, predicates);

    } else {

      // fallback: scan all edges of u and filter by predicates

      auto all = container_.get_edges(u);

      if (predicates.empty()) return all;

      return parlay::filter(all, [&](const Edge& e) {

        return MatchAllPredicates(predicates, e);

      });

    }

  }



  EdgeSet<Edge> get_edges(uintV u) const { return container_.get_edges(u); }



  // NOTE: for containers without get_edges_ref (e.g., CSR),

  // this returns a thread_local buffer that is overwritten on each call.

  const parlay::sequence<Edge>& get_edges_ref(uintV u) const {

    if constexpr (detail::has_get_edges_ref<Container, Edge>::value) {

      return container_.get_edges_ref(u);

    } else {

      thread_local parlay::sequence<Edge> tls_buf;

      tls_buf = container_.get_edges(u);  // copy

      return tls_buf;

    }

  }



  template <class Visitor>
  void for_each_edge(
      uintV u, const std::vector<Predicate>& predicates,
      Visitor&& vis) const {
    if constexpr (detail::has_for_each<Container, Predicate, Edge>::value) {
      if constexpr (std::is_same_v<TemporalInfo, TimeInterval>) {
        if (!predicates.empty() &&
            predicates[0].kind() == PredicateKind::kCover) {
          container_.for_each_cover(
              u, static_cast<uintT>(predicates[0].ts()),
              std::forward<Visitor>(vis));
          return;
        }
      }
      container_.for_each(u, predicates, std::forward<Visitor>(vis));
    } else {
      auto es = get_edges(u, predicates);
      for (const auto& e : es) vis(e);
    }
  }

  template <class Visitor>
  void for_each_edge_parallel(
      uintV u, const std::vector<Predicate>& predicates,
      Visitor&& vis) const {
    if constexpr (detail::has_for_each<Container, Predicate, Edge>::value) {
      if constexpr (std::is_same_v<TemporalInfo, TimeInterval>) {
        if (!predicates.empty() &&
            predicates[0].kind() == PredicateKind::kCover) {
          container_.for_each_cover_parallel(
              u, static_cast<uintT>(predicates[0].ts()),
              std::forward<Visitor>(vis));
          return;
        }
      }
      container_.for_each(u, predicates, std::forward<Visitor>(vis));
    } else {
      auto es = get_edges(u, predicates);
      for (const auto& e : es) vis(e);
    }
  }

  template <class F>

  inline void get_edges_streaming(uintV u, const std::vector<Predicate>& preds, F&& f) const {

    for_each_edge(u, preds, std::forward<F>(f));

  }



  template <typename Func>

  auto vertex_map(const VertexSet& vertex_set, Func func) const

      -> parlay::sequence<std::decay_t<decltype(func(uintV{}))>> {

    using Out = std::decay_t<decltype(func(uintV{}))>;

    return parlay::map(vertex_set, [&](uintV u) { return static_cast<Out>(func(u)); });

  }



  template <typename Func>

  auto edge_map(const EdgeSet<Edge>& edge_set, Func func) const

      -> parlay::sequence<std::decay_t<decltype(func(std::declval<Edge>()))>> {

    using Out = std::decay_t<decltype(func(std::declval<Edge>()))>;

    return parlay::map(edge_set,

                       [&](const Edge& e) { return static_cast<Out>(func(e)); });

  }



  std::vector<PredicateKind> supported_predicates() const {

    if constexpr (detail::has_supported_predicates<Container>::value) {

      return container_.supported_predicates();

    } else {

      // fallback: unknown / no acceleration info

      return {};

    }

  }



  // Compatibility wrappers with previous API names.

  EdgeSet<Edge> GetEdges(uintV u) const { return get_edges(u); }



  template <typename Fn>

  EdgeSet<Edge> GetEdges(uintV u, Fn f) const {

    auto all = get_edges(u);

    return parlay::filter(all, f);

  }



  void ReadFromPbbsFile(const std::string& filename) {

    if constexpr (detail::has_read_pbbs<Container>::value) {

      container_.ReadFromPbbsFile(filename);

      if constexpr (detail::has_num_vertices<Container>::value) {

        n_ = container_.num_vertices();

      }

    } else {

      throw std::runtime_error("ReadFromPbbsFile not supported by this Container");

    }

  }



  // -------------------- Extracted static CSR --------------------

  struct ExtractedGraph {

    uintV n;

    parlay::sequence<size_t> offsets;  // size n+1

    parlay::sequence<uintV> edges;     // flattened adj (neighbors)

    size_t m() const { return edges.size(); }

  };



  ExtractedGraph extract_graph(

    const std::vector<Predicate>& predicates) const {



  if constexpr (detail::has_extract_cover_dense<Container>::value) {

    if (predicates.size() == 1 &&

        predicates[0].kind() == PredicateKind::kCover) {



      ExtractedGraph result;

      result.n = num_vertices();

      std::cout

    << "[extract] fast_path=cpam_cover t="

    << predicates[0].ts()

    << std::endl;



      container_.extract_cover_dense(

          static_cast<uintT>(predicates[0].ts()),

          result.offsets,

          result.edges);

      return result;

    }

  }





  uintV n = num_vertices();



  parlay::sequence<size_t> deg(n);



  parlay::parallel_for(0, static_cast<size_t>(n), [&](size_t uu) {

    deg[uu] =

        num_neighbors(static_cast<uintV>(uu), predicates);

  });



  auto scan_result = parlay::scan(deg);

  auto& prefix = scan_result.first;

  const size_t total_edges = scan_result.second;



  parlay::sequence<size_t> offsets =

      parlay::sequence<size_t>::uninitialized(

          static_cast<size_t>(n) + 1);



  parlay::parallel_for(0, static_cast<size_t>(n), [&](size_t u) {

    offsets[u] = prefix[u];

  });



  offsets[static_cast<size_t>(n)] = total_edges;



  parlay::sequence<uintV> out =

      parlay::sequence<uintV>::uninitialized(total_edges);



  parlay::parallel_for(0, static_cast<size_t>(n), [&](size_t uu) {

    const uintV u = static_cast<uintV>(uu);

    size_t w = offsets[u];



    for_each_edge(u, predicates, [&](const Edge& e) {

      out[w++] = e.v;

    });

  });



  return ExtractedGraph{

      n,

      std::move(offsets),

      std::move(out)};

}



  template <typename PredFn, typename TI = TemporalInfo>

  typename std::enable_if<std::is_same<TI, TimeInterval>::value, ExtractedGraph>::type

  extract_graph_bruteforce(uintT t, PredFn pred_fun) const {

    uintV n = num_vertices();

    parlay::sequence<size_t> deg(n);



    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {

      uintV u = (uintV)uu;

      const auto& all = get_edges_ref(u);

      size_t c = 0;

      for (const auto& e : all) {

        const auto& ti = e.temporal_info;

        if (ti.first <= t && t <= ti.second && pred_fun(e)) c++;

      }

      deg[u] = c;

    });



    parlay::sequence<size_t> offsets(n + 1);

    offsets[0] = 0;

    for (uintV u = 0; u < n; u++) offsets[u + 1] = offsets[u] + deg[u];



    parlay::sequence<uintV> out =

        parlay::sequence<uintV>::uninitialized(offsets[n]);



    parlay::parallel_for(0, (size_t)n, [&](size_t uu) {

      uintV u = (uintV)uu;

      const auto& all = get_edges_ref(u);

      size_t w = offsets[u];

      for (const auto& e : all) {

        const auto& ti = e.temporal_info;

        if (ti.first <= t && t <= ti.second && pred_fun(e)) out[w++] = e.v;

      }

    });



    return ExtractedGraph{n, std::move(offsets), std::move(out)};

  }

  size_t raw_out_degree(uintV u) const {

    return container_.out_degree(u);

}



  inline bool edge_matches(

      const Edge& e,

      const std::vector<Predicate>& predicates) const {

    if (predicates.empty()) return true;

    return MatchAllPredicates(predicates, e);

  }



  template <class Visitor>

  inline void for_each_raw_edge(uintV u, Visitor&& vis) const {

    auto all = container_.get_edges(u);

    for (const auto& e : all) {

      vis(e);

    }

  }



template <class Visitor>
inline void parallel_for_each_raw_edge_indexed(
    uintV u, size_t grain_size, Visitor&& vis) const {
  if constexpr (detail::has_raw_edge_indexed<Container>::value) {
    container_.parallel_for_each_raw_edge_indexed(
        u, grain_size, std::forward<Visitor>(vis));
  } else {
    // Existing interval container path; use the wrapper fallback.
    const auto& all = get_edges_ref(u);
    const size_t d = all.size();
    if (d > grain_size) {
      parlay::parallel_for(0, d, [&](size_t j) {
        vis(j, all[j]);
      });
    } else {
      for (size_t j = 0; j < d; ++j) {
        vis(j, all[j]);
      }
    }
  }
}


 private:

  uintV n_;

  Container container_;

};



template <typename Weight>

using DefaultTemporalTimestampContainer = CSR<Weight, Timestamp>;



template <typename Weight,

          typename Container = DefaultTemporalTimestampContainer<Weight>>

using TemporalTimestampGraph = TemporalGraph<Weight, Timestamp, Container>;



template <typename Weight, typename Container = CSR<Weight, TimeInterval>>

using TemporalIntervalGraphGeneric = TemporalGraph<Weight, TimeInterval, Container>;



template <typename T = int>

std::pair<uintV, parlay::sequence<TemporalEdge<int, uintT>>> ReadTemporalGraphFromTxt(

    const std::string& filename) {

  std::ifstream ifs(filename);

  uintV u, v;

  uintT timestamp;

  parlay::sequence<TemporalEdge<int, uintT>> edges;

  uintV n = 0;

  while (ifs >> u >> v >> timestamp) {

    edges.push_back({u, v, 1, timestamp});

    n = std::max(n, std::max(u, v) + 1);

  }

  parlay::sort_inplace(edges, [](const auto& a, const auto& b) {

    return a.temporal_info < b.temporal_info;

  });

  return std::make_pair(n, edges);

}



#endif  // TEMPORAL_GRAPH_H_