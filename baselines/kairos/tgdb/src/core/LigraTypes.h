#ifndef CORE_LIGRA_TYPES_H_
#define CORE_LIGRA_TYPES_H_

#include "ligra/parallel.h"

namespace core {

// Ligra defines vertice ids and edge weights as intE (instead of uintE) on
// when graphs are weighted. See parallel.h for intE vs uintE defs, and vertex.h
// for vertex / edge type defs.
typedef uintE VertexId;

// We're using the same type as timestamp.
typedef uintE Timestamp;

// And yet again, using the same type as edge weight.
// TODO(jmftrindade): Make sure that these are matching the expectations in
// parallel.h
typedef intE EdgeWeight;

}  // namespace core

#endif  // CORE_LIGRA_TYPES_H_
