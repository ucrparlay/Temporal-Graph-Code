CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

INCLUDE(FindProtobuf)
FIND_PACKAGE(Protobuf REQUIRED)
FIND_PACKAGE(GRPC REQUIRED)

set(PROTOS
    ${CMAKE_CURRENT_SOURCE_DIR}/tgdb_service.proto
)

set(PROTO_SRC_DIR ${CMAKE_CURRENT_BINARY_DIR})
include_directories(${PROTO_SRC_DIR})

protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS ${PROTOS})
grpc_generate_cpp(GRPC_SRCS GRPC_HDRS ${PROTO_SRC_DIR} ${PROTOS})

ADD_LIBRARY(tgdb_service
    ${PROTO_SRCS}
    ${GRPC_SRCS}
)
TARGET_LINK_LIBRARIES(tgdb_service
    gRPC::grpc++_reflection
    protobuf::libprotobuf
)

# For deterministic parallel builds.
ADD_CUSTOM_TARGET(proto_gen DEPENDS ${PROTO_SRCS} ${PROTO_HDRS})
