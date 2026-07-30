#ifndef CORE_ORDERING_PREDICATES_H_
#define CORE_ORDERING_PREDICATES_H_

#include "core/TemporalEdge.h"

// clang-format off
//
// include order matters here; need to remove pbbs and use just ligra
#include "pbbs/common/sampleSort.h"
#include "pbbs/common/sequence.h"
#include "ligra/vertex.h"  // needed to remove ambiguity from ::sequence
#include "ligra/ligra_app.h"
// clang-format on

namespace core {

/**
 * Subset of Allen's interval algebra.
 *
 * See:
 * https://en.wikipedia.org/wiki/Allen%27s_interval_algebra
 * http://gothma.github.io/allen-slider/ (interactive visualization)
 */
namespace ordering_predicates {

// Enum for applications using ordering predicates to stitch together temporal
// paths.
enum class PathStitchingOp {
  kNone = 0,
  kSucceeds = 1,
  kStrictlySucceeds = 2,
  kOverlaps = 3
};

// Previous edge in the path happens *before* next edge in the path.
//
// in_ngh ends <= out_ngh starts
struct VertexPrecedes {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInEndTime(in_ngh) <= v->getOutStartTime(out_ngh);
  }
};

// lhs <= rhs (temporal edge version)
struct EdgePrecedes {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.EndTime() <= rhs.StartTime();
  }
};

// lhs <= rhs (template version)
template <typename T>
struct Precedes {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_et <= rhs_st;
  }
};

// Previous edge in the path happens *before* next edge in the path.
//
// in_ngh ends < out_ngh starts
struct VertexStrictlyPrecedes {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInEndTime(in_ngh) < v->getOutStartTime(out_ngh);
  }
};

// lhs < rhs (temporal edge version)
struct EdgeStrictlyPrecedes {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.EndTime() < rhs.StartTime();
  }
};

// lhs < rhs (template version)
template <typename T>
struct StrictlyPrecedes {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_et < rhs_st;
  }
};

// Previous edge in the path happens *after* next edge in the path.
//
// in_ngh starts >= out_ngh ends
//
// NOTE: path going through vertex v is *not* time-respecting.
struct VertexSucceeds {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) >= v->getOutEndTime(out_ngh);
  }
};

// lhs >= rhs (temporal edge version)
struct EdgeSucceeds {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() >= rhs.EndTime();
  }
};

// lhs >= rhs (template version)
template <typename T>
struct Succeeds {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st >= rhs_et;
  }
};

// Previous edge in the path happens *after* next edge in the path.
//
// in_ngh starts > out_ngh ends
//
// NOTE: path going through vertex v is *not* time-respecting.
struct VertexStrictlySucceeds {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) >= v->getOutEndTime(out_ngh);
  }
};

// lhs > rhs (temporal edge version)
struct EdgeStrictlySucceeds {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() > rhs.EndTime();
  }
};

// lhs > rhs (template version)
template <typename T>
struct StrictlySucceeds {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st > rhs_et;
  }
};

// Previous edge in the path contains or equals next edge in the path.
//
// in_ngh[ out_ngh{ }out_ngh ]in_ngh
struct VertexContains {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) <= v->getOutStartTime(out_ngh) &&
           v->getInEndTime(in_ngh) >= v->getOutEndTime(out_ngh);
  }
};

// lhs[ rhs{ }rhs ]lhs and lhs ends might equal rhs ends (temporal edge version)
struct EdgeContains {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() <= rhs.StartTime() && lhs.EndTime() >= rhs.EndTime();
  }
};

// lhs[ rhs{ }rhs ]lhs and lhs ends might equal rhs (template version)
template <typename T>
struct Contains {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st <= rhs_st && lhs_et >= rhs_et;
  }
};

// Previous edge in the path strictly contains (meaning not equal) next edge in
// the path.
//
// in_ngh[ out_ngh{ }out_ngh ]in_ngh
struct VertexStrictlyContains {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) < v->getOutStartTime(out_ngh) &&
           v->getInEndTime(in_ngh) > v->getOutEndTime(out_ngh);
  }
};

// lhs[ rhs{ }rhs ]lhs (temporal edge version)
struct EdgeStrictlyContains {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() < rhs.StartTime() && lhs.EndTime() > rhs.EndTime();
  }
};

// lhs[ rhs{ }rhs ]lhs (template version)
template <typename T>
struct StrictlyContains {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st < rhs_st && lhs_et > rhs_et;
  }
};

// Previous edge in the path is finished by next edge in the path.
//
// in_ngh[ out_ngh{ }out_ngh ]in_ngh, with out_ngh end time == in_ngh end time
struct VertexFinishedBy {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) < v->getOutStartTime(out_ngh) &&
           v->getInEndTime(in_ngh) == v->getOutEndTime(out_ngh);
  }
};

// lhs[ rhs{ }rhs ]lhs, with lhs end time == rhs end time (temporal edge
// version)
struct EdgeFinishedBy {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() < rhs.StartTime() && lhs.EndTime() == rhs.EndTime();
  }
};

// lhs[ rhs{ }rhs ]lhs, with lhs end time == rhs end time (template version)
template <typename T>
struct FinishedBy {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st < rhs_st && lhs_et == rhs_et;
  }
};

// Previous edge in the path overlaps with next edge in the path.
//
// in_ngh[ out_ngh{ ]in_ngh }out_ngh
struct VertexOverlaps {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) < v->getOutStartTime(out_ngh) &&
           v->getInEndTime(in_ngh) < v->getOutEndTime(out_ngh);
  }
};

// lhs[ rhs{ ]lhs }rhs (temporal edge version)
struct EdgeOverlaps {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() < rhs.StartTime() && lhs.EndTime() < rhs.EndTime();
  }
};

// lhs[ rhs{ ]lhs }rhs (template version)
template <typename T>
struct Overlaps {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st < rhs_st && lhs_et < rhs_et;
  }
};

// Previous edge in the path happens at the same time as next edge in the path.
//
// in_ngh == out_ngh
struct VertexEquals {
  constexpr bool operator()(asymmetricVertex *v, uintE in_ngh,
                            uintE out_ngh) const {
    return v->getInStartTime(in_ngh) == v->getOutStartTime(out_ngh) &&
           v->getInEndTime(in_ngh) == v->getOutEndTime(out_ngh);
  }
};

// lhs == rhs (temporal edge version)
struct EdgeEquals {
  constexpr bool operator()(const TemporalEdge &lhs,
                            const TemporalEdge &rhs) const {
    return lhs.StartTime() == rhs.StartTime() && lhs.EndTime() == rhs.EndTime();
  }
};

// lhs == rhs (template version)
template <typename T>
struct Equals {
  constexpr bool operator()(const T &lhs_st, const T &lhs_et, const T &rhs_st,
                            const T &rhs_et) const {
    return lhs_st == rhs_st && lhs_et == rhs_et;
  }
};

}  // namespace ordering_predicates

}  // namespace core

#endif  // CORE_ORDERING_PREDICATES_H_
