#ifndef TEMPORAL_EDGE_H_
#define TEMPORAL_EDGE_H_

#include <utility>  // pair

template <typename Info, typename TemporalInfo>
class TemporalEdge {
 public:
  int u;  // from
  int v;  // to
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
