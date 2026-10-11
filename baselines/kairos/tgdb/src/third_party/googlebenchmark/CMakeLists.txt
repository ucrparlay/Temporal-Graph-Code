# Resources:
#   - http://www.kaizou.org/2014/11/gtest-cmake/
#   - http://bit.ly/2cx70Pk
#   - https://github.com/snikulov/google-test-examples

CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(googlebenchmark-project
    GIT_REPOSITORY "https://github.com/google/benchmark"

    # MeasureProcessCPUTime() hasn't been released yet, as of v1.4.1.
    #    GIT_TAG "v1.4.1"
    GIT_TAG "v1.5.6"

    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    INSTALL_COMMAND ""
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release;-DBENCHMARK_ENABLE_GTEST_TESTS=OFF;-DBENCHMARK_ENABLE_ASSEMBLY_TESTS=OFF;-DBENCHMARK_ENABLE_TESTING=OFF
)

ExternalProject_Get_Property(googlebenchmark-project SOURCE_DIR)
SET(GBENCH_INCLUDE_DIRS ${SOURCE_DIR}/include PARENT_SCOPE)

ExternalProject_Get_Property(googlebenchmark-project BINARY_DIR)
SET(GBENCH_LIBS_DIR ${BINARY_DIR}/src PARENT_SCOPE)
SET(GBENCH_LIBS_DIR ${BINARY_DIR}/src)  # current scope
SET(GBENCH_LIB ${GBENCH_LIBS_DIR}/libbenchmark.a PARENT_SCOPE)

ADD_LIBRARY(benchmark STATIC IMPORTED)
SET_PROPERTY(TARGET benchmark PROPERTY IMPORTED_LOCATION ${GBENCH_LIB})
