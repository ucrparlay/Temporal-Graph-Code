CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(stxxl-project
    GIT_REPOSITORY "git@github.com:stxxl/stxxl.git"
    GIT_TAG "master"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    INSTALL_COMMAND ""
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release
)

ExternalProject_Get_Property(stxxl-project SOURCE_DIR)
SET(STXXL_INCLUDE_DIRS
  ${SOURCE_DIR}/include;${CMAKE_CURRENT_BINARY_DIR}/src/stxxl-project-build/include PARENT_SCOPE)

ExternalProject_Get_Property(stxxl-project BINARY_DIR)
SET(STXXL_LIBS_DIRS ${BINARY_DIR}/lib PARENT_SCOPE)
SET(STXXL_LIBS_DIRS ${BINARY_DIR}/lib)  # current scope
SET(STXXL_LIB "${STXXL_LIBS_DIRS}/libstxxl.a" PARENT_SCOPE)

ADD_LIBRARY(stxxl STATIC IMPORTED)
SET_PROPERTY(TARGET stxxl PROPERTY IMPORTED_LOCATION "${STXXL_LIB}")
