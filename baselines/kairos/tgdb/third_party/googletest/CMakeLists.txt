# Resources:
#   - http://www.kaizou.org/2014/11/gtest-cmake/
#   - http://bit.ly/2cx70Pk
#   - https://github.com/snikulov/google-test-examples

CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(googletest-project
    GIT_REPOSITORY "https://github.com/google/googletest"
    GIT_TAG "release-1.8.1"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    INSTALL_COMMAND ""
)

ExternalProject_Get_Property(googletest-project SOURCE_DIR)
SET(GTEST_INCLUDE_DIRS ${SOURCE_DIR}/googletest/include PARENT_SCOPE)

ExternalProject_Get_Property(googletest-project BINARY_DIR)
SET(GTEST_LIBS_DIRS ${BINARY_DIR}/googlemock/gtest PARENT_SCOPE)
SET(GTEST_LIBS_DIRS ${BINARY_DIR}/googlemock/gtest)  # current scope
SET(GTEST_LIB "${GTEST_LIBS_DIRS}/libgtest.a" PARENT_SCOPE)
SET(GTEST_MAIN_LIB "${GTEST_LIBS_DIRS}/libgtest_main.a" PARENT_SCOPE)

ADD_LIBRARY(gtest STATIC IMPORTED)
SET_PROPERTY(TARGET gtest PROPERTY IMPORTED_LOCATION "${GTEST_LIB}")

ADD_LIBRARY(gtest_main STATIC IMPORTED)
SET_PROPERTY(TARGET gtest_main PROPERTY IMPORTED_LOCATION "${GTEST_MAIN_LIB}")
