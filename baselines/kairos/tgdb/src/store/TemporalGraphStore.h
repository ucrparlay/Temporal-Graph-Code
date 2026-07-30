#ifndef STORE_TEMPORAL_GRAPH_STORE_H_
#define STORE_TEMPORAL_GRAPH_STORE_H_

#include "core/TemporalEdge.h"
#include "core/TemporalGraph.h"

#include <map>
#include <memory>
#include <numeric>
#include <vector>

#include "cilk/cilk.h"
#include "glog/logging.h"

using core::TemporalEdge;
using core::TemporalGraph;

namespace store {

class TemporalGraphStore {
 private:
  // TODO: take edge sizes into account for better buffer size?
  const int kEdgesBufferMaxSize = 4 * 1024;

  // Buffer of temporal edges that have not yet been added to a PST.
  // Only need this because the PST is not dynamic yet.
  std::vector<TemporalEdge> edges_buffer_;

  // snapshot -> temporal graph
  // FIXME: with this we don't know where each vertex is stored?
  std::map<size_t, TemporalGraph> graphs_;

 public:
  TemporalGraphStore() : edges_buffer_(), graphs_() {
    if (edges_buffer_.size() >= kEdgesBufferMaxSize) {
      LOG(INFO) << "In-memory edges buffer has reached capacity." << std::endl;
    }

    edges_buffer_.reserve(kEdgesBufferMaxSize);
  }

  void AddEdges(const std::vector<TemporalEdge>& edges) {
    // TODO: if we've reached buffer capacity, create PST.
    edges_buffer_.insert(edges_buffer_.end(), edges.begin(), edges.end());
  }

  void AddEdge(const TemporalEdge& edge) {
    // TODO: if we've reached buffer capacity, create PST.
    edges_buffer_.push_back(edge);
  }

  // Resets in-memory buffers. On-disk data is not deleted.
  void Reset() {
    edges_buffer_.clear();
    graphs_.clear();
  }
};

}  // namespace store

#endif  // STORE_TEMPORAL_GRAPH_STORE_H_
