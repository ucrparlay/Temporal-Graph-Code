#ifndef CORE_EDGE_H_
#define CORE_EDGE_H_

#include <iostream>
#include <string>

#include "LigraTypes.h"

namespace core {

class Edge {
 private:
  VertexId source_id_;
  VertexId dest_id_;

 public:
  Edge() : source_id_(), dest_id_() {}

  explicit Edge(const VertexId& source_id, const VertexId& dest_id)
      : source_id_(source_id), dest_id_(dest_id) {}

  // Getters / setters.
  const VertexId& SourceId() const { return source_id_; }
  const VertexId& DestId() const { return dest_id_; }

  // No two vertices may have the same id.
  friend bool operator==(const Edge& lhs, const Edge& rhs) {
    return (lhs.source_id_ == rhs.source_id_ && lhs.dest_id_ == rhs.dest_id_);
  }
  friend bool operator!=(const Edge& lhs, const Edge& rhs) {
    return !(lhs == rhs);
  }

  friend std::ostream& operator<<(std::ostream& os, const Edge& e) {
    return (os << e.source_id_ << " " << e.dest_id_);
  }

  friend std::istream& operator>>(std::istream& is, Edge& e) {
    return (is >> e.source_id_ >> e.dest_id_);
  }
};

}  // namespace core

#endif  // CORE_EDGE_H_
