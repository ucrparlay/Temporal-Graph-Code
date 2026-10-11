CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

ADD_EXECUTABLE(client client.cc)
ADD_DEPENDENCIES(client
    tgdb_service

    # custom target: protobuf compile.
    proto_gen

    # 3rd party projects.
    googlelog-project
)
TARGET_LINK_LIBRARIES(client
    tgdb_service

    # 3rd party static libs.
    ${GLOG_LIB}
)
