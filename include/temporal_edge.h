#ifndef TEMPORAL_EDGE_H_
#define TEMPORAL_EDGE_H_

#include <string>

#include "types.h"

template <typename WeightType, typename TemporalType>
class TemporalEdge {
 public:
  uintV u;       // from
  uintV v;       // to
  WeightType w;  // weight
  TemporalType temporal_info;

  bool operator==(const TemporalEdge& other) const {
    return u == other.u && v == other.v && w == other.w &&
           temporal_info == other.temporal_info;
  }

  operator std::string() const {
    return "TemporalTimestampEdge(" + std::to_string(this->u) + ", " +
           std::to_string(this->v) + ", " + std::to_string(this->w) + ", " +
           std::to_string(this->temporal_info) + ")";
  }
};

using TimeInterval = std::pair<uintT, uintT>;
template <typename Weight>
using TemporalIntervalEdge = TemporalEdge<Weight, TimeInterval>;

using Timestamp = uintT;
template <typename Weight>
using TemporalTimestampEdge = TemporalEdge<Weight, Timestamp>;

#endif  // TEMPORAL_EDGE_H_
