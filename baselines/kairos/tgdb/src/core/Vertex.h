#ifndef CORE_VERTEX_H_
#define CORE_VERTEX_H_

#include "LigraTypes.h"

namespace core {

class Vertex {
 private:
  VertexId id_;

  // Private default ctor: don't want vertices without ids.
  Vertex() {}

 public:
  Vertex(const VertexId& id) : id_(id) {}

  // Getters / setters.
  const VertexId& Id() const { return id_; }

  // No two vertices may have the same id.
  friend bool operator==(const Vertex& lhs, const Vertex& rhs) {
    return (lhs.id_ == rhs.id_);
  }
  friend bool operator!=(const Vertex& lhs, const Vertex& rhs) {
    return !(lhs == rhs);
  }
};

}  // namespace core

#endif  // CORE_VERTEX_H_
