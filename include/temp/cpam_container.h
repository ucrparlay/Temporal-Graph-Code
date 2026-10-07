// CPAM container for interval temporal graphs.
//
// Semantics:
//   An interval edge e=(u,v,[l,r]) is inserted into u's active
//   adjacency at timestamp l and removed at timestamp r+1.
//
// Fast predicate:
//   Cover(t): l <= t <= r
//
// Storage:
//   adj_[u] stores each full temporal Edge
//   For vertex u, edge id j refers to adj_[u][j].

#ifndef CPAM_CONTAINER_H_
#define CPAM_CONTAINER_H_

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cpam/cpam.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "predicate.h"
#include "temporal_edge.h"
#include "types.h"

template <typename WeightType, typename TemporalType = TimeInterval,
          size_t BlockSize = 256>
class CPAMContainer {
 public:
  static_assert(std::is_same_v<TemporalType, TimeInterval>,
                "CPAMContainer is specialized for TimeInterval graphs.");

  using Edge = TemporalEdge<WeightType, TemporalType>;
  using Predicate = TemporalPredicate<TemporalType, Edge>;
  using PredicateKind = typename Predicate::Kind;
  using Key = std::uint32_t;

 private:
  struct SetEntry {
    using key_t = Key;
    static inline bool comp(const key_t& a, const key_t& b) { return a < b; }
  };
  using Map = cpam::pam_set<SetEntry, BlockSize>;

  // Persistent version
  struct Version {
    uintT time;
    Map root;
    Version(uintT t, const Map& m) : time(t), root(m) {}
    Version(uintT t, Map&& m) : time(t), root(std::move(m)) {}
  };
  struct Event {
    Key key;
    uintT time;
    bool insert;
  };

  static_assert(sizeof(Event) <= 16, "CPAMContainer::Event unexpectedly large");

 public:
  explicit CPAMContainer(uintV n) : n_(n), m_(0), adj_(n), versions_(n) {}
  void Init(const parlay::sequence<Edge>& edge_set) { init(edge_set); }
  void init(const parlay::sequence<Edge>& edge_set) {
    m_ = edge_set.size();
    parlay::sequence<Edge> all = edge_set;
    parlay::sort_inplace(all, [](const Edge& a, const Edge& b) {
      if (a.u != b.u) {
        return a.u < b.u;
      }
      if (a.v != b.v) {
        return a.v < b.v;
      }
      if (a.temporal_info.first != b.temporal_info.first) {
        return a.temporal_info.first < b.temporal_info.first;
      }
      return a.temporal_info.second < b.temporal_info.second;
    });

    // Locate the raw adjacency range of every source vertex.
    //
    //   adj_[u] = stable immutable sequence of outgoing temporal edges.

    parlay::sequence<size_t> start(static_cast<size_t>(n_) + 1);
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      const uintV u = static_cast<uintV>(uu);
      auto it =
          std::lower_bound(all.begin(), all.end(), u,
                           [](const Edge& e, uintV x) { return e.u < x; });
      start[uu] = static_cast<size_t>(it - all.begin());
    });
    start[n_] = all.size();

    // Build stable per-vertex raw adjacency.
    adj_ = parlay::sequence<parlay::sequence<Edge>>(n_);
    constexpr size_t kParallelThreshold = 2048;
    constexpr size_t kGrainSize = 1000;
    parlay::parallel_for(
        0, static_cast<size_t>(n_),
        [&](size_t uu) {
          const size_t l = start[uu];
          const size_t r = start[uu + 1];
          const size_t d = r - l;
          if (d == 0) {
            return;
          }
          adj_[uu] = parlay::sequence<Edge>(d);
          if (d >= kParallelThreshold) {
            parlay::parallel_for(
                0, d, [&](size_t j) { adj_[uu][j] = all[l + j]; }, kGrainSize);
          } else {
            std::copy(all.begin() + l, all.begin() + r, adj_[uu].begin());
          }
        },
        1);
    all = parlay::sequence<Edge>();
    start = parlay::sequence<size_t>();
    versions_.clear();
    versions_.resize(n_);

    // Each source vertex owns an independent persistent history.
    parlay::parallel_for(0, static_cast<size_t>(n_), [&](size_t uu) {
      BuildVersions(static_cast<uintV>(uu));
    });
  }

  uintV num_vertices() const { return n_; }
  size_t num_edges() const { return m_; }
  size_t out_degree(uintV u) const { return adj_[u].size(); }
  const parlay::sequence<Edge>& get_edges_ref(uintV u) const { return adj_[u]; }
  parlay::sequence<Edge> get_edges(uintV u) const { return adj_[u]; }

  // Materialized predicate query
  parlay::sequence<Edge> query(uintV u,
                               const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) {
      return get_edges(u);
    }
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr) {
      const uintT t = static_cast<uintT>(cover->ts());
      auto out = MaterializeCover(u, t);
      if (predicates.size() == 1) {
        return out;
      }
      return parlay::filter(out, [&](const Edge& e) {
        return MatchAllPredicates(predicates, e);
      });
    }
    return parlay::filter(adj_[u], [&](const Edge& e) {
      return MatchAllPredicates(predicates, e);
    });
  }
  // Number of matching neighbors
  size_t num_neighbors(uintV u, const std::vector<Predicate>& predicates) const {
    if (predicates.empty()) {
      return out_degree(u);
    }
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr && predicates.size() == 1) {
      const Map* root = FindVersion(u, static_cast<uintT>(cover->ts()));
      return root == nullptr ? 0 : root->size();
    }
    return query(u, predicates).size();
  }

  // Sequential Cover(t) traversal
  template <class Visitor>
  void for_each_cover(uintV u, uintT t, Visitor&& vis) const {
    const Map* Version = FindVersion(u, t);
    if (Version == nullptr) return;
    const auto& edges = adj_[u];
    Map::Tree::iterate_seq(Version->root,[&](const auto& entry) {
      vis(edges[static_cast<size_t>(entry)]);
    });
  }

  // Parallel Cover(t) traversal
  template <class Visitor>
  void for_each_cover_parallel(uintV u, uintT t, Visitor&& vis) const {
    const Map* Version = FindVersion(u, t);
    if (Version == nullptr) return;
    const auto& edges = adj_[u];
    if(Version->size() < kParallelThreshold) {
      Map::Tree::iterate_seq(Version->root,[&](const auto& entry) {
        vis(edges[static_cast<size_t>(entry)]);
      });
    }
    else{
      Map::foreach_index(*Version, [&](const auto& entry, size_t /*index*/) {
        vis(edges[static_cast<size_t>(entry)]);
     });
    }
  }

  // Generic streaming interface expected by TemporalGraph
  template <class Visitor>
  void for_each(uintV u, const std::vector<Predicate>& predicates,
                Visitor&& vis) const {
    if (predicates.empty()) {
      for (const auto& e : adj_[u]) {
        vis(e);
      }
      return;
    }
    // Cover(t)
    const Predicate* cover = FindCover(predicates);
    if (cover != nullptr) {
      const uintT t = static_cast<uintT>(cover->ts());
      if (predicates.size() == 1) {
        for_each_cover(u, t, std::forward<Visitor>(vis));

      } else {
        for_each_cover(u, t, [&](const Edge& e) {
          if (MatchAllPredicates(predicates, e)) {
            vis(e);
          }
        });
      }
      return;
    }
    for (const auto& e : adj_[u]) {
      if (MatchAllPredicates(predicates, e)) {
        vis(e);
      }
    }
  }
  std::vector<PredicateKind> supported_predicates() const {
    return {PredicateKind::kCover};
  }

 private:
  uintV n_ = 0;
  size_t m_ = 0;
  // Immutable raw temporal adjacency.
  //   adj_[u][j]
  parlay::sequence<parlay::sequence<Edge>> adj_;

  // Persistent histories.
  // Every CPAM key stored in versions_[u] is a local index into adj_[u].
  std::vector<std::vector<Version>> versions_;

  // Build persistent history for one source vertex
  void BuildVersions(uintV u) {
    const auto& edges = adj_[u];
    const size_t d = edges.size();
    if (d == 0) {
      return;
    }
    const std::uint64_t max_local_edges =
        static_cast<std::uint64_t>(std::numeric_limits<Key>::max()) + 1ULL;

    if (static_cast<std::uint64_t>(d) > max_local_edges) {
      throw std::runtime_error(
          "CPAMContainer: vertex degree exceeds "
          "32-bit local edge-id capacity");
    }

    // Generate endpoint events.
    parlay::sequence<Event> events;
    events.reserve(2 * d);
    const uintT kMaxTime = std::numeric_limits<uintT>::max();
    for (size_t j = 0; j < d; ++j) {
      const Edge& e = edges[j];
      const uintT l = static_cast<uintT>(e.temporal_info.first);
      const uintT r = static_cast<uintT>(e.temporal_info.second);
      if (r < l) {
        throw std::runtime_error("CPAMContainer: interval edge has r < l");
      }

      // Local edge id:
      //
      //   key j -> adj_[u][j]
      const Key key = static_cast<Key>(j);

      // Active beginning at l.
      events.push_back(Event{key, l, true});

      // Closed interval [l,r]:
      //
      // inactive beginning at r+1.
      if (r != kMaxTime) {
        events.push_back(Event{key, static_cast<uintT>(r + 1), false});
      }
    }

    // Sort endpoint events by:
    //
    //   (time, delete-before-insert, local-edge-id)

    parlay::sort_inplace(events, [](const Event& a, const Event& b) {
      if (a.time != b.time) {
        return a.time < b.time;
      }
      if (a.insert != b.insert) {
        return a.insert < b.insert;
      }
      return a.key < b.key;
    });

    // Count distinct timestamps.
    size_t num_versions = 1;

    for (size_t i = 1; i < events.size(); ++i) {
      if (events[i].time != events[i - 1].time) {
        ++num_versions;
      }
    }
    std::vector<Version> history;
    history.reserve(num_versions);
    // Sweep events and construct persistent roots.
    Map current;

    size_t p = 0;

    while (p < events.size()) {
      const uintT t = events[p].time;
      size_t q = p + 1;
      while (q < events.size() && events[q].time == t) {
        ++q;
      }
      // Apply every endpoint update occurring at t.
      for (size_t i = p; i < q; ++i) {
        const Event& ev = events[i];
        if (ev.insert) {
          current =
              Map::insert(std::move(current), ev.key);
        } else {
          current = Map::remove(std::move(current), ev.key);
        }
      }
      history.emplace_back(t, current);
      p = q;
    }
    versions_[u] = std::move(history);
  }


  const Predicate* FindCover(const std::vector<Predicate>& predicates) const {
    for (const auto& p : predicates) {
      if (p.kind() == PredicateKind::kCover) {
        return &p;
      }
    }
    return nullptr;
  }


  const Map* FindVersion(uintV u, uintT t) const {  // Return the latest version whose timestamp <= t.
    const auto& history = versions_[u];
    if (history.empty() || t < history.front().time) {
      return nullptr;
    }
    size_t lo = 0;
    size_t hi = history.size();
    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if (history[mid].time <= t) {
        lo = mid + 1;
      } else hi = mid;
    }
    return &history[lo - 1].root;
  }

  // Materialize Cover(t)
  parlay::sequence<Edge> MaterializeCover(uintV u, uintT t) const {
    const Map* root = FindVersion(u, t);
    if (root == nullptr || root->size() == 0) {
      return {};
    }
    const auto& edges = adj_[u];
    parlay::sequence<Edge> out(root->size());
    Map::foreach_index(*root, [&](const auto& entry, size_t i) {
      const Key id = entry;
      out[i] = edges[static_cast<size_t>(id)];
    });
    return out;
  }
};

#endif  // CPAM_CONTAINER_H_