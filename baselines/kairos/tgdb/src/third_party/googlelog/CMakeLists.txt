# Resources:
#   - https://github.com/rsakamoto/dexter/blob/13bac2f372bf0beeba673187c39d657978d71890/ext/glog/CMakeLists.txt

CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(googlelog-project
    GIT_REPOSITORY "https://github.com/google/glog"
    #GIT_TAG "master"
    GIT_TAG "v0.4.0"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    BUILD_IN_SOURCE 1
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ./autogen.sh && ./configure
    BUILD_COMMAND make
    INSTALL_COMMAND ""
)

SET(GLOG_INCLUDE_DIRS ${CMAKE_CURRENT_BINARY_DIR}/src/googlelog-project/src PARENT_SCOPE)

ExternalProject_Get_Property(googlelog-project BINARY_DIR)
SET(GLOG_LIBS_DIRS ${BINARY_DIR}/.libs PARENT_SCOPE)
SET(GLOG_LIBS_DIRS ${BINARY_DIR}/.libs)  # current scope
SET(GLOG_LIB "${GLOG_LIBS_DIRS}/libglog.so" PARENT_SCOPE)

ADD_LIBRARY(googlelog SHARED IMPORTED)
SET_PROPERTY(TARGET googlelog PROPERTY IMPORTED_LOCATION "${GLOG_LIB}")
