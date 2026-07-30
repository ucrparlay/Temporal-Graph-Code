#ifndef GENERATORS_TEMPORAL_EDGE_STREAM_H_
#define GENERATORS_TEMPORAL_EDGE_STREAM_H_

#include "core/Edge.h"
#include "core/LigraTypes.h"
#include "core/TemporalEdge.h"

#include <cmath>
#include <iostream>
#include <random>

#include "glog/logging.h"

using core::Edge;
using core::TemporalEdge;
using core::VertexId;

namespace generators {

// Default sorting order is a strict-weak-ordering by:
//  1. start time asc
//  2. end time asc
//  3. source vertex id asc
//  4. dest vertex id asc
struct TemporalEdgeCmp {
  TemporalEdge min_value() const {
    return TemporalEdge(Edge(std::numeric_limits<VertexId>::min(),
                             std::numeric_limits<VertexId>::min()),
                        std::numeric_limits<time_t>::min(),
                        std::numeric_limits<time_t>::min());
  }

  TemporalEdge max_value() const {
    return TemporalEdge(Edge(std::numeric_limits<VertexId>::max(),
                             std::numeric_limits<VertexId>::max()),
                        std::numeric_limits<time_t>::max(),
                        std::numeric_limits<time_t>::max());
  }

  bool operator()(const TemporalEdge& lhs, const TemporalEdge& rhs) const {
    if (lhs.StartTime() != rhs.StartTime()) {
      return lhs.StartTime() < rhs.StartTime();
    }

    if (lhs.EndTime() != rhs.EndTime()) {
      return lhs.EndTime() < rhs.EndTime();
    }

    if (lhs.SourceId() != rhs.SourceId()) {
      return lhs.SourceId() < rhs.SourceId();
    }

    return lhs.DestId() < rhs.DestId();
  }
};

class TemporalEdgeStream {
 private:
  // Number of events per second for the poisson process.
  const double kAvgTemporalEdgesPerSecond = 1.0;

  // The min duration for a temporal edge, in seconds.
  const time_t kMinTemporalEdgeDurationSecs = 1;

  // The average duration of temporal edges, in seconds.
  const time_t kAvgTemporalEdgeDurationSecs = 10;

  // Min vertex id value allowed in the stream.
  VertexId min_allowed_vertex_id_ = 0;

  // Max value allowed in the stream.
  VertexId max_allowed_vertex_id_;

  // Actual min vertex id value observed so far in the stream.
  VertexId actual_min_vertex_id_;

  // Actual max vertex id value observed so far in the stream.
  VertexId actual_max_vertex_id_;

  // Current timestamp in the stream.
  time_t current_start_time_;

  // Random number generator.
  std::mt19937 generator_;

  // Vertex ids are log-normally distributed.
  std::lognormal_distribution<double> vertex_id_distribution_;

  // Inter-arrival times are exponentially distributed (poisson process with
  // average number of events per second). This is used to sample start times.
  std::exponential_distribution<double> inter_arrival_distribution_;

  // We assume durations to be uniformly distributed. Durations sampled from
  // this distribution are used to derive end times.
  std::uniform_int_distribution<time_t> duration_distribution_;

  // For iterator interface.
  uint64_t counter_;
  TemporalEdge current_;

  // True if edge directions are reversed (useful for temporal path algorithms,
  // such as "Latest Departure"), false otherwise.
  bool is_reverse_ = false;

  // No default ctor.
  TemporalEdgeStream() {}

  // ------- Helper methods -------
  VertexId NextVertexId() {
    VertexId id = std::round(vertex_id_distribution_(generator_));

    // Resample in case we get a vertex id out of bounds of the min / max
    // allowed.
    //
    // NOTE: In practice, sampling a vertex id larger than the max allowed
    // vertex id happens more often than sampling one smaller than the min
    // allowed.
    while (id < min_allowed_vertex_id_ || id > max_allowed_vertex_id_) {
      id = std::round(vertex_id_distribution_(generator_));
    }

    actual_max_vertex_id_ = std::max(id, actual_max_vertex_id_);
    actual_min_vertex_id_ = std::min(id, actual_min_vertex_id_);

    return id;
  }

  time_t NextStartTime() {
    current_start_time_ +=
        (time_t)(std::round(inter_arrival_distribution_(generator_)));
    return current_start_time_;
  }

  time_t NextDuration() { return duration_distribution_(generator_); }

  TemporalEdge NextTemporalEdge() {
    VertexId source = NextVertexId();
    VertexId dest = NextVertexId();

    // Discard self-edges: this may take a long time, depending on the vertex
    // distribution parameters.
    while (source == dest) {
      dest = NextVertexId();
    }

    time_t start_time_secs = NextStartTime();
    time_t end_time_secs = start_time_secs + NextDuration();

    if (is_reverse_) {
      std::swap(source, dest);
    }

    return TemporalEdge(Edge(source, dest), start_time_secs, end_time_secs);
  }

 public:
  typedef TemporalEdge value_type;

  explicit TemporalEdgeStream(
      uint64_t num_edges, VertexId min_allowed_vertex_id,
      VertexId max_allowed_vertex_id, bool is_reverse = false,
      // NOTE: to start at "now", just pass in time(NULL) instead.
      time_t start_time = 0)
      : min_allowed_vertex_id_(min_allowed_vertex_id),
        max_allowed_vertex_id_(max_allowed_vertex_id),
        actual_min_vertex_id_(std::numeric_limits<VertexId>::max()),
        actual_max_vertex_id_(std::numeric_limits<VertexId>::min()),
        current_start_time_(start_time),
        generator_(std::random_device{}()),
        // TODO: consider using an exponential instead.
        vertex_id_distribution_(
            min_allowed_vertex_id /* mean */,
            log(sqrt(max_allowed_vertex_id * 5.0)) /* stddev */),
        inter_arrival_distribution_(kAvgTemporalEdgesPerSecond),
        duration_distribution_(
            kMinTemporalEdgeDurationSecs /* min */,
            (kMinTemporalEdgeDurationSecs + kAvgTemporalEdgeDurationSecs) *
                2 /* max */),
        counter_(num_edges),
        current_(NextTemporalEdge()),
        is_reverse_(is_reverse) {}

  // Iterator interface.
  const TemporalEdge& operator*() const { return current_; }
  const TemporalEdge* operator->() const { return &current_; }
  TemporalEdgeStream& operator++() {
    --counter_;
    current_ = NextTemporalEdge();
    return *this;
  }

  bool empty() const { return counter_ == 0; }

  VertexId MinVertexId() const {
    CHECK(empty()) << "Cannot retrieve min vertex id for partial stream.";

    return actual_min_vertex_id_;
  }

  VertexId MaxVertexId() const {
    CHECK(empty()) << "Cannot retrieve max vertex id for partial stream.";

    return actual_max_vertex_id_;
  }
};

}  // namespace generators

#endif  // GENERATORS_TEMPORAL_EDGE_STREAM_H_
