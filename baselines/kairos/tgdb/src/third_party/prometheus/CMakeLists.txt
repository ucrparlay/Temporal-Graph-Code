CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(prometheus-project
    GIT_REPOSITORY "git@github.com:jupp0r/prometheus-cpp.git"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    BUILD_IN_SOURCE 1
    UPDATE_COMMAND git submodule update --init --recursive
    CONFIGURE_COMMAND cmake
    -DBUILD_SHARED_LIBS=ON
    -DENABLE_TESTING=OFF
    -DENABLE_PULL=OFF
    -DENABLE_PUSH=OFF
    -DUSE_THIRDPARTY_LIBRARIES=ON
    GIT_TAG "master"
    BUILD_COMMAND make -j8
    INSTALL_COMMAND ""
    DEPENDS googletest-project
)

ExternalProject_Get_Property(prometheus-project SOURCE_DIR)

SET(PROMETHEUS_INCLUDE_DIRS_CORE ${SOURCE_DIR}/core/include PARENT_SCOPE)
SET(PROMETHEUS_INCLUDE_DIRS_PULL ${SOURCE_DIR}/pull/include PARENT_SCOPE)
SET(PROMETHEUS_INCLUDE_DIRS_PUSH ${SOURCE_DIR}/push/include PARENT_SCOPE)

ExternalProject_Get_Property(prometheus-project BINARY_DIR)
SET(PROMETHEUS_LIBS_DIRS ${BINARY_DIR}/lib PARENT_SCOPE)
SET(PROMETHEUS_LIBS_DIRS ${BINARY_DIR}/lib)  # current scope

# Usually apps will just use core and pull. See:
# https://github.com/jupp0r/prometheus-cpp
# https://github.com/bdangit/prometheus-cpp-example/blob/master/CMakeLists.txt
SET(PROMETHEUS_LIB_CORE  "${PROMETHEUS_LIBS_DIRS}/libprometheus-cpp-core.so" PARENT_SCOPE)
SET(PROMETHEUS_LIB_PULL  "${PROMETHEUS_LIBS_DIRS}/libprometheus-cpp-pull.so" PARENT_SCOPE)
SET(PROMETHEUS_LIB_PUSH  "${PROMETHEUS_LIBS_DIRS}/libprometheus-cpp-push.so" PARENT_SCOPE)

ADD_LIBRARY(prometheus SHARED IMPORTED)
SET_PROPERTY(TARGET prometheus PROPERTY IMPORTED_LOCATION "${PROMETHEUS_LIB}")
