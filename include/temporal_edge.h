#ifndef TEMPORAL_EDGE_H_
#define TEMPORAL_EDGE_H_

#include <utility>  // pair

#include "types.h"

template <typename Info, typename TemporalInfo>
class TemporalEdge {
 public:
  vertexType u;  // from
  vertexType v;  // to
  Info info;
  TemporalInfo temporal_info;
};

typedef std::pair<int, int> TemporalInterval;
template <typename Info>
class TemporalIntervalEdge : public TemporalEdge<Info, TemporalInterval> {};

typedef int Timestamp;
template <typename Info>
class TemporalTimestampEdge : public TemporalEdge<Info, Timestamp> {};

#endif  // TEMPORAL_EDGE_H_
