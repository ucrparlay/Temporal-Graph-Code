#ifndef TEMPORAL_EDGE_H_
#define TEMPORAL_EDGE_H_

template <typename Info>
class TemporalIntervalEdge {
  int u;   // from
  int v;   // to
  int st;  // start
  int ed;  // end
  Info info;
};

template <typename Info>
class TemporalTimestampEdge {
  int u;   // from
  int v;   // to
  int ts;  // timestamp
  Info info;
};

#endif  // TEMPORAL_EDGE_H_
