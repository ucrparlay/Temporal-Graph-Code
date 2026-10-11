CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

# Temporal ligra library is a wrapper around Ligra framework where we define our
# own edge map functions, e.g., temporalEdgeMap.
ADD_LIBRARY(temporal_ligra INTERFACE)
TARGET_INCLUDE_DIRECTORIES(temporal_ligra INTERFACE .)
ADD_DEPENDENCIES(temporal_ligra
    # core::TemporalGraph is used in temporalEdgeMap.
    core
)

TARGET_LINK_LIBRARIES(temporal_ligra INTERFACE
    core
)
