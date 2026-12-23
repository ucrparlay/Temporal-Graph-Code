#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "temporal_graph.h"
#include "types.h"
#include "parlay/parallel.h"
#include "parlay/primitives.h"
#include "parlay/sequence.h"

namespace temporal_ttc_detail {

using Wide = unsigned __int128;
using SignedWide = __int128;

struct Span {
    const uintT* data;
    size_t size;
    uintT operator[](size_t i) const { return data[i]; }
};

// Safe binary search bounds even when t +/- delta exceeds uintT.
inline Wide CountInRange(Span a, SignedWide lo, SignedWide hi) {
    if (!a.size || lo > hi) return 0;
    const auto* begin = a.data;
    const auto* end = begin + a.size;
    const auto* first = std::lower_bound(begin, end, lo,
        [](uintT t, SignedWide b) { return SignedWide(t) < b; });
    const auto* last = std::upper_bound(first, end, hi,
        [](SignedWide b, uintT t) { return b < SignedWide(t); });
    return Wide(last - first);
}

// Counts a <= b <= c with c - a <= delta.
// All three lists are sorted. No per-triangle allocation.
inline Wide CountOrdered(Span a, Span b, Span c, int64_t delta) {
    if (!a.size || !b.size || !c.size) return 0;
    if (a.size == 1 && b.size == 1 && c.size == 1) {
        return a[0] <= b[0] && b[0] <= c[0] &&
               SignedWide(c[0]) - SignedWide(a[0]) <= delta;
    }

    // A highly repeated pair with two singleton sides is common in
    // interaction graphs. Count by binary search rather than scanning.
    if (b.size == 1 && c.size == 1)
        return b[0] <= c[0] ? CountInRange(a, SignedWide(c[0]) - delta, b[0]) : 0;
    if (a.size == 1 && c.size == 1)
        return a[0] <= c[0] && SignedWide(c[0]) - SignedWide(a[0]) <= delta
            ? CountInRange(b, a[0], c[0]) : 0;
    if (a.size == 1 && b.size == 1)
        return a[0] <= b[0] ? CountInRange(c, b[0], SignedWide(a[0]) + delta) : 0;

    if (a[0] > b[b.size - 1] || b[0] > c[c.size - 1] ||
        SignedWide(c[0]) - SignedWide(a[a.size - 1]) > delta)
        return 0;

    size_t lo_c = 0, hi_c = 0;
    size_t lo_b = 0, hi_b = 0, before_b = 0;
    Wide window_sum = 0, answer = 0;

    for (size_t i = 0; i < a.size; ++i) {
        const uintT t = a[i];
        const SignedWide limit = SignedWide(t) + delta;

        // Add C timestamps <= t + delta, weighted by #B <= C.
        while (hi_c < c.size && SignedWide(c[hi_c]) <= limit) {
            while (hi_b < b.size && b[hi_b] <= c[hi_c]) ++hi_b;
            window_sum += Wide(hi_b);
            ++hi_c;
        }

        // Remove C timestamps < t.
        while (lo_c < hi_c && c[lo_c] < t) {
            while (lo_b < b.size && b[lo_b] <= c[lo_c]) ++lo_b;
            window_sum -= Wide(lo_b);
            ++lo_c;
        }

        // Exclude B timestamps < t from every remaining C.
        while (before_b < b.size && b[before_b] < t) ++before_b;
        answer += window_sum - Wide(hi_c - lo_c) * before_b;
    }

    return answer;
}

// All-equal triples, preserving multiplicities.
inline Wide CountEqual(Span a, Span b, Span c) {
    if (!a.size || !b.size || !c.size) return 0;
    if (a.size == 1 && b.size == 1 && c.size == 1)
        return a[0] == b[0] && b[0] == c[0];

    if (b.size == 1 && c.size == 1)
        return b[0] == c[0] ? CountInRange(a, b[0], b[0]) : 0;
    if (a.size == 1 && c.size == 1)
        return a[0] == c[0] ? CountInRange(b, a[0], a[0]) : 0;
    if (a.size == 1 && b.size == 1)
        return a[0] == b[0] ? CountInRange(c, a[0], a[0]) : 0;

    size_t i = 0, j = 0, k = 0;
    Wide answer = 0;
    while (i < a.size && j < b.size && k < c.size) {
        const uintT t = std::max(a[i], std::max(b[j], c[k]));
        while (i < a.size && a[i] < t) ++i;
        while (j < b.size && b[j] < t) ++j;
        while (k < c.size && c[k] < t) ++k;
        if (i == a.size || j == b.size || k == c.size) break;
        if (a[i] != t || b[j] != t || c[k] != t) continue;
        const size_t i0 = i, j0 = j, k0 = k;
        do { ++i; } while (i < a.size && a[i] == t);
        do { ++j; } while (j < b.size && b[j] == t);
        do { ++k; } while (k < c.size && c[k] == t);
        answer += Wide(i - i0) * (j - j0) * (k - k0);
    }
    return answer;
}

struct WideCounts {
    Wide static_triangles = 0;
    std::array<Wide, 8> motifs{};
    void add(const WideCounts& other) {
        static_triangles += other.static_triangles;
        for (size_t i = 0; i < 8; ++i) motifs[i] += other.motifs[i];
    }
};

// Pair slots: uv, uw, vw. Direction 0 means forward in this
// local (u,v,w) labeling, 1 means the reverse direction.
// ETTC direction class numbers D1..D8 (zero-based here).
constexpr int directions[8][3] = {
    {0,0,0}, {0,1,1}, {0,0,1}, {0,1,0},
    {1,0,0}, {1,1,1}, {1,0,1}, {1,1,0}
};

// ETTC temporal orderings pi_1..pi_6.
constexpr int orders[6][3] = {
    {0,1,2}, {1,0,2}, {0,2,1},
    {1,2,0}, {2,0,1}, {2,1,0}
};

// Motif number M1..M8 for each ordering and direction class.
constexpr int motif[6][8] = {
    {7,6,5,8,3,2,4,1},
    {5,3,7,4,6,1,8,2},
    {3,2,1,4,7,6,8,5},
    {1,7,3,8,2,5,4,6},
    {6,1,2,8,5,3,4,7},
    {2,5,6,4,1,7,8,3}
};

// Common case: exactly one temporal edge in each chosen direction.
// For distinct timestamps only one of the six orders is valid. Ties retain
// ETTC's non-strict ordering semantics, including the cyclic correction.
inline void CountSingleton(uintT x, uintT y, uintT z,
                           int d, int64_t delta, WideCounts& result) {
    const uintT lo = std::min(x, std::min(y, z));
    const uintT hi = std::max(x, std::max(y, z));
    if (SignedWide(hi) - SignedWide(lo) > delta) return;

    if (x != y && x != z && y != z) {
        int p;
        if (x < y) {
            p = y < z ? 0 : (x < z ? 2 : 4);
        } else {
            p = x < z ? 1 : (y < z ? 3 : 5);
        }
        ++result.motifs[motif[p][d] - 1];
        return;
    }

    if (lo == hi && (d == 3 || d == 6)) {
        ++result.motifs[3];
        ++result.motifs[7];
        return;
    }

    if (x <= y && y <= z) ++result.motifs[motif[0][d] - 1];
    if (y <= x && x <= z) ++result.motifs[motif[1][d] - 1];
    if (x <= z && z <= y) ++result.motifs[motif[2][d] - 1];
    if (y <= z && z <= x) ++result.motifs[motif[3][d] - 1];
    if (z <= x && x <= y) ++result.motifs[motif[4][d] - 1];
    if (z <= y && y <= x) ++result.motifs[motif[5][d] - 1];
}

inline void CountTriangle(const Span (&s)[3][2], int64_t delta,
                          WideCounts& result) {
    ++result.static_triangles;
    for (int d = 0; d < 8; ++d) {
        const Span a[3] = {s[0][directions[d][0]],
                           s[1][directions[d][1]],
                           s[2][directions[d][2]]};
        if (!a[0].size || !a[1].size || !a[2].size) continue;

        if (a[0].size == 1 && a[1].size == 1 && a[2].size == 1) {
            CountSingleton(a[0][0], a[1][0], a[2][0], d, delta, result);
            continue;
        }

        for (int p = 0; p < 6; ++p) {
            const Wide x = CountOrdered(a[orders[p][0]],
                                        a[orders[p][1]],
                                        a[orders[p][2]], delta);
            result.motifs[motif[p][d] - 1] += x;
        }

        // ETTC D4/D7 corrections: an all-same-time directed cycle
        // contributes once to M4 and once to M8, not three each.
        if (d == 3 || d == 6) {
            const Wide correction = 2 * CountEqual(a[0], a[1], a[2]);
            result.motifs[3] -= correction;
            result.motifs[7] -= correction;
        }
    }
}

inline uint64_t Narrow(Wide x) {
    if (x > std::numeric_limits<uint64_t>::max())
        throw std::overflow_error("TTC count exceeds uint64_t");
    return static_cast<uint64_t>(x);
}

}  // namespace temporal_ttc_detail

struct TemporalTriangleCounts {
    uint64_t static_triangles = 0;
    std::array<uint64_t, 8> motif_counts{};  // ETTC M1..M8

    uint64_t total() const {
        temporal_ttc_detail::Wide s = 0;
        for (auto x : motif_counts) s += x;
        return temporal_ttc_detail::Narrow(s);
    }
};

// Read-only auxiliary index built from a directed timestamp TS-CSR.
// One index can serve any number of delta queries.
class TemporalTriangleIndex {
    struct Event {
        uintV lo, hi;
        uintT t;
        bool reverse;
    };
    struct Pair {
        uintV begin, split;  // End is the next pair's begin.
    };
    struct Arc {
        uintV src, dst;
        uintV pair;
    };

    size_t n_ = 0;
    parlay::sequence<uintT> times_;
    parlay::sequence<Pair> pairs_;
    parlay::sequence<Arc> arcs_;
    parlay::sequence<uintV> offsets_;

    size_t End(size_t u) const {
        return u + 1 < n_ ? offsets_[u + 1] : arcs_.size();
    }

    temporal_ttc_detail::Span GetSpan(size_t pair, uintV from,
                                      uintV to) const {
        const Pair& p = pairs_[pair];
        if (from < to) return {times_.data() + p.begin, p.split - p.begin};
        return {times_.data() + p.split, pairs_[pair + 1].begin - p.split};
    }

    // Seek the first destination >= target when the current destination
    // is smaller. Exponential search costs O(log(gap+1)), so all seeks
    // in an intersection retain linear total work in the list lengths.
    size_t Gallop(size_t i, size_t end, uintV target) const {
        const size_t remaining = end - i;
        size_t step = 1;
        while (step < remaining && arcs_[i + step].dst < target) {
            if (step >= remaining - step) {
                step = remaining;
                break;
            }
            step *= 2;
        }

        size_t lo = i + 1;
        size_t hi = step < remaining ? i + step + 1 : end;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            if (arcs_[mid].dst < target) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    void CountEdge(size_t ei, int64_t delta,
                   temporal_ttc_detail::WideCounts& result) const {
        using namespace temporal_ttc_detail;
        const Arc& uv = arcs_[ei];
        const uintV u = uv.src, v = uv.dst;

        size_t i = offsets_[u], j = offsets_[v];
        const size_t ie = End(u), je = End(v);
        if (i == ie || j == je) return;

        // Merge similarly sized forward lists. Gallop only on a
        // substantially longer list, avoiding overhead on balanced lists.
        const bool gallop_i = (ie - i) / 8 >= je - j;
        const bool gallop_j = (je - j) / 8 >= ie - i;

        // These two spans are common to every triangle on this DAG edge.
        const Span uv_f = GetSpan(uv.pair, u, v);
        const Span uv_r = GetSpan(uv.pair, v, u);

        while (i < ie && j < je) {
            const Arc& uw = arcs_[i];
            const Arc& vw = arcs_[j];

            if (uw.dst < vw.dst) {
                i = gallop_i ? Gallop(i, ie, vw.dst) : i + 1;
                continue;
            }

            if (vw.dst < uw.dst) {
                j = gallop_j ? Gallop(j, je, uw.dst) : j + 1;
                continue;
            }

            const uintV w = uw.dst;
            const Span lists[3][2] = {
                {uv_f, uv_r},
                {GetSpan(uw.pair, u, w), GetSpan(uw.pair, w, u)},
                {GetSpan(vw.pair, v, w), GetSpan(vw.pair, w, v)}
            };
            CountTriangle(lists, delta, result);
            ++i;
            ++j;
        }
    }

    // Fixed-size leaf tasks + recursive parallel reduction. Unlike a
    // worker-count-dependent block partition, the critical path contains
    // at most a constant number of edge tasks plus O(log s) reductions.
    temporal_ttc_detail::WideCounts CountRange(
            size_t l, size_t r, int64_t delta) const {
        using namespace temporal_ttc_detail;
        constexpr size_t kEdgeGrain = 64;

        if (r - l <= kEdgeGrain) {
            WideCounts local;
            for (size_t i = l; i < r; ++i) CountEdge(i, delta, local);
            return local;
        }

        const size_t mid = l + (r - l) / 2;
        WideCounts left, right;
        parlay::par_do(
            [&]() { left = CountRange(l, mid, delta); },
            [&]() { right = CountRange(mid, r, delta); });
        left.add(right);
        return left;
    }

public:
    template <class GraphT>
    explicit TemporalTriangleIndex(const GraphT& G) {
        using Edge = typename GraphT::Edge;
        using EdgeTimestamp = std::decay_t<
            decltype(std::declval<const Edge&>().temporal_info)>;
        static_assert(std::is_same_v<EdgeTimestamp, Timestamp>,
                      "TTC requires timestamp edges, not intervals");
        static_assert(std::is_integral_v<Timestamp>,
                      "TTC requires integral timestamps");

        n_ = static_cast<size_t>(G.num_vertices());
        if (n_ && n_ - 1 > std::numeric_limits<uintV>::max())
            throw std::overflow_error("TTC vertex ID overflow");

        // Use TS-CSR's existing adjacency interface. Input is directed;
        // remove self-loops but preserve every other temporal edge.
        parlay::sequence<size_t> counts(n_, 0);
        std::atomic<bool> bad(false), bad_time(false);
        parlay::parallel_for(0, n_, [&](size_t u) {
            size_t k = 0;
            for (const auto& e : G.get_edges(static_cast<uintV>(u))) {
                if (e.v >= n_) { bad.store(true, std::memory_order_relaxed); continue; }
                if (e.v == u) continue;
                if constexpr (std::is_signed_v<EdgeTimestamp> ||
                              sizeof(EdgeTimestamp) > sizeof(uintT)) {
                    const auto t = temporal_ttc_detail::SignedWide(e.temporal_info);
                    if (t < 0 || t > std::numeric_limits<uintT>::max())
                        bad_time.store(true, std::memory_order_relaxed);
                }
                ++k;
            }
            counts[u] = k;
        });
        if (bad.load()) throw std::runtime_error("Invalid TTC vertex ID");

        if (bad_time.load())
            throw std::overflow_error("TTC timestamp outside uintT range");

        auto scan = parlay::scan(counts);
        auto& starts = scan.first;
        const size_t m = scan.second;
        // s <= m, so this also bounds every pair ID and DAG offset.
        if (m > std::numeric_limits<uintV>::max() ||
            m == std::numeric_limits<size_t>::max())
            throw std::overflow_error("TTC edge offset overflow");
        parlay::sequence<Event> events(m);

        parlay::parallel_for(0, n_, [&](size_t u) {
            size_t i = starts[u];
            const uintV from = static_cast<uintV>(u);
            for (const auto& e : G.get_edges(from)) {
                if (e.v == from) continue;
                const uintV to = e.v;
                events[i++] = {std::min(from, to), std::max(from, to),
                               static_cast<uintT>(e.temporal_info), from > to};
            }
        });

        // Pair grouping; within each direction timestamps are sorted.
        parlay::sort_inplace(events, [](const Event& a, const Event& b) {
            if (a.lo != b.lo) return a.lo < b.lo;
            if (a.hi != b.hi) return a.hi < b.hi;
            if (a.reverse != b.reverse) return a.reverse < b.reverse;
            return a.t < b.t;
        });

        auto groups = parlay::filter(
            parlay::delayed_seq<size_t>(m, [](size_t i) { return i; }),
            [&](size_t i) {
                return i == 0 || events[i].lo != events[i-1].lo ||
                                 events[i].hi != events[i-1].hi;
            });

        const size_t s = groups.size();
        times_ = parlay::sequence<uintT>(m);
        pairs_ = parlay::sequence<Pair>(s + 1);
        pairs_[s] = {static_cast<uintV>(m), static_cast<uintV>(m)};
        arcs_ = parlay::sequence<Arc>(s);
        parlay::parallel_for(0, m, [&](size_t i) { times_[i] = events[i].t; });

        auto degree = std::make_unique<std::atomic<size_t>[]>(n_);
        parlay::parallel_for(0, n_, [&](size_t u) {
            degree[u].store(0, std::memory_order_relaxed);
        });

        parlay::parallel_for(0, s, [&](size_t i) {
            const size_t l = groups[i], r = i + 1 < s ? groups[i+1] : m;
            // First reverse-direction event. All events in each pair are
            // grouped with forward direction before reverse direction.
            size_t lo = l, hi = r;
            while (lo < hi) {
                const size_t mid = lo + (hi - lo) / 2;
                if (events[mid].reverse) hi = mid;
                else lo = mid + 1;
            }
            pairs_[i] = {static_cast<uintV>(l), static_cast<uintV>(lo)};
            degree[events[l].lo].fetch_add(1, std::memory_order_relaxed);
            degree[events[l].hi].fetch_add(1, std::memory_order_relaxed);
        });

        // Degree-oriented undirected projection. The order (degree, ID)
        // is fixed and total, hence each static triangle is visited once.
        parlay::parallel_for(0, s, [&](size_t i) {
            const Event& e = events[groups[i]];
            const size_t du = degree[e.lo].load(std::memory_order_relaxed);
            const size_t dv = degree[e.hi].load(std::memory_order_relaxed);
            const bool forward = du <= dv;  // lo < hi breaks equal-degree ties.
            const auto id = static_cast<uintV>(i);
            arcs_[i] = forward ? Arc{e.lo, e.hi, id} : Arc{e.hi, e.lo, id};
        });

        // Release large temporary input arrays before constructing offsets.
        events = parlay::sequence<Event>();
        groups = parlay::sequence<size_t>();
        counts = parlay::sequence<size_t>();
        starts = parlay::sequence<size_t>();

        parlay::sort_inplace(arcs_, [](const Arc& a, const Arc& b) {
            return a.src < b.src || (a.src == b.src && a.dst < b.dst);
        });

        parlay::parallel_for(0, n_, [&](size_t u) {
            degree[u].store(0, std::memory_order_relaxed);
        });
        parlay::parallel_for(0, s, [&](size_t i) {
            degree[arcs_[i].src].fetch_add(1, std::memory_order_relaxed);
        });
        auto out_scan = parlay::scan(parlay::delayed_seq<uintV>(
            n_, [&](size_t u) {
                return static_cast<uintV>(degree[u].load(std::memory_order_relaxed));
            }));
        offsets_ = std::move(out_scan.first);
    }

    // Persistent auxiliary array payload; excludes input TS-CSR,
    // temporary build arrays, query scratch, object/allocator overhead.
    size_t index_memory_bytes() const {
        return times_.size() * sizeof(uintT) +
               pairs_.size() * sizeof(Pair) +
               arcs_.size() * sizeof(Arc) +
               offsets_.size() * sizeof(uintV);
    }

    size_t num_static_edges() const { return arcs_.size(); }
    size_t num_temporal_edges() const { return times_.size(); }

    TemporalTriangleCounts Count(int64_t delta) const {
        using namespace temporal_ttc_detail;
        if (delta < 0) throw std::invalid_argument("Negative TTC delta");

        // Work O(m*Delta), span O(Delta*sqrt(m)) for the query,
        // where Delta is maximum incident temporal degree.
        const WideCounts sum = CountRange(0, arcs_.size(), delta);
        TemporalTriangleCounts result;
        result.static_triangles = Narrow(sum.static_triangles);
        for (size_t i = 0; i < 8; ++i)
            result.motif_counts[i] = Narrow(sum.motifs[i]);
        return result;
    }
};

template <class GraphT>
TemporalTriangleCounts TemporalTriangleCounting(const GraphT& G,
                                                int64_t delta) {
    TemporalTriangleIndex index(G);
    return index.Count(delta);
}
