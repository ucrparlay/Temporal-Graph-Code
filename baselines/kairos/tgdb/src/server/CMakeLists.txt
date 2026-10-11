CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

ADD_EXECUTABLE(server server.cc)
ADD_DEPENDENCIES(server
    core
    store
    tgdb_service

    # custom target: protobuf compile
    proto_gen

    # 3rd party projects.
    googlelog-project
    prometheus-project
)
TARGET_LINK_LIBRARIES(server
    core
    store
    tgdb_service

    # 3rd party static libs.
    ${GLOG_LIB}
    ${PROMETHEUS_LIB_CORE}
    ${PROMETHEUS_LIB_PULL}
)
