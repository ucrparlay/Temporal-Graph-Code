#ifndef CORE_TEMPORAL_EDGE_H_
#define CORE_TEMPORAL_EDGE_H_

#include "core/Edge.h"
#include "core/Interval.h"
#include "core/LigraTypes.h"

// TODO: more portable type and higher resolution for timestamps?
#include <ctime>
#include <iostream>
#include <limits>
#include <tuple>

namespace core {

// Even more simplified: just have it as std::tuple.
typedef std::tuple<VertexId, VertexId, Timestamp, Timestamp, EdgeWeight>
    WghTemporalEdgeTuple;
// TODO(jmftrindade): Do this better instead of copy-paste both types.
// Take a look at "remove_ith_field" in utils.h.
typedef std::tuple<VertexId, Timestamp, Timestamp, EdgeWeight>
    WghTemporalEdgeTupleSlice;

using TEdge = core::WghTemporalEdgeTuple;
using TEdgeSlice = core::WghTemporalEdgeTupleSlice;

// Field numbers.
#define TEDGESLICE_VERTEX 0
#define TEDGESLICE_START_TIME 1
#define TEDGESLICE_END_TIME 2
#define TEDGESLICE_WEIGHT 3

// Returns lvalue reference to vertex (field 0) of a temporal edge. Vertex can
// either be the source or destination of the temporal edge.
inline const VertexId& Vertex(const TEdgeSlice& edge) {
  return std::get<TEDGESLICE_VERTEX>(edge);
}

// Returns lvalue reference to start_time (field 2) of a temporal edge.
inline const Timestamp& StartTime(const TEdgeSlice& edge) {
  return std::get<TEDGESLICE_START_TIME>(edge);
}

// Returns lvalue reference to end_time (field 3) of a temporal edge.
inline const Timestamp& EndTime(const TEdgeSlice& edge) {
  return std::get<TEDGESLICE_END_TIME>(edge);
}

// Returns lvalue reference to weight (field 4) of a temporal edge.
inline const EdgeWeight& Weight(const TEdgeSlice& edge) {
  return std::get<TEDGESLICE_WEIGHT>(edge);
}

// Returns lvalue reference to duration of a temporal edge.
inline Timestamp Duration(const TEdgeSlice& edge) {
  return EndTime(edge) - StartTime(edge);
}

/**
 * Functor objects:
 *
 * 1. Min start time (minST).
 * 2. Max start time (maxST).
 * 3. Min duration (minDur).
 * 4. Max duration (maxDur).
 */
struct minST {
  TEdgeSlice operator()(const TEdgeSlice& a, const TEdgeSlice& b) {
    return (StartTime(a) < StartTime(b)) ? a : b;
  }
};
struct maxST {
  TEdgeSlice operator()(const TEdgeSlice& a, const TEdgeSlice& b) {
    return (StartTime(a) > StartTime(b)) ? a : b;
  }
};
struct minDur {
  TEdgeSlice operator()(const TEdgeSlice& a, const TEdgeSlice& b) {
    Timestamp d1 = Duration(a);
    Timestamp d2 = Duration(b);

    return (d1 < d2) ? a : b;
  }
};
struct maxDur {
  TEdgeSlice operator()(const TEdgeSlice& a, const TEdgeSlice& b) {
    Timestamp d1 = Duration(a);
    Timestamp d2 = Duration(b);

    return (d1 > d2) ? a : b;
  }
};

// Slightly more complex: a struct with named attributes.
template <class intT>
struct TemporalEdgeSimplified {
  intT source;
  intT dest;
  intT weight;
  intT start_time;
  intT end_time;
  TemporalEdgeSimplified(intT source_, intT dest_, intT weight_,
                         intT start_time_, intT end_time_)
      : source(source_),
        dest(dest_),
        weight(weight_),
        start_time(start_time_),
        end_time(end_time_) {}
};

class TemporalEdge {
 private:
  Edge edge_;
  TimeInterval time_interval_secs_;

  // Can't construct without providing tstamps.
  explicit TemporalEdge(const Edge& edge) : edge_() {}

 public:
  // Needed for stl containers.
  TemporalEdge() : edge_(0, 0), time_interval_secs_(0, 0) {}

  explicit TemporalEdge(const Edge& edge, time_t start_time_secs,
                        time_t end_time_secs)
      : edge_(edge), time_interval_secs_(start_time_secs, end_time_secs) {}

  // If no end time specified, assume +infinity.
  explicit TemporalEdge(const Edge& edge, time_t start_time_secs)
      : edge_(edge),
        time_interval_secs_(start_time_secs,
                            std::numeric_limits<time_t>::max()) {}

  explicit TemporalEdge(const Edge& edge,
                        const TimeInterval& time_interval_secs)
      : edge_(edge), time_interval_secs_(time_interval_secs) {}

  // Getters.
  const VertexId& SourceId() const { return edge_.SourceId(); }
  const VertexId& DestId() const { return edge_.DestId(); }
  time_t StartTime() const { return time_interval_secs_.X(); }
  time_t EndTime() const { return time_interval_secs_.Y(); }
  double DurationSecs() const { return EndTime() - StartTime(); }

  friend bool operator==(const TemporalEdge& lhs, const TemporalEdge& rhs) {
    if (lhs.edge_ != rhs.edge_) {
      return false;
    }

    if (lhs.time_interval_secs_ != rhs.time_interval_secs_) {
      return false;
    }

    return true;
  }

  friend bool operator!=(const TemporalEdge& lhs, const TemporalEdge& rhs) {
    return !(lhs == rhs);
  }

  friend std::ostream& operator<<(std::ostream& os, const TemporalEdge& e) {
    os << e.edge_ << " ";
    os << e.time_interval_secs_;

    // We add this new line here for temporal edge stream generator app.
    // See stxxl + std::copy uses in
    // src/apps/TemporalEdgeStreamGenerator_main.cc
    os << std::endl;
    return os;
  }

  friend std::istream& operator>>(std::istream& is, TemporalEdge& e) {
    is >> e.edge_;
    is >> e.time_interval_secs_;
    return is;
  }
};

}  // namespace core

#endif  // CORE_TEMPORAL_EDGE_H_
