CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(memkind-project
    GIT_REPOSITORY "git@github.com:memkind/memkind.git"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    BUILD_IN_SOURCE 1
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ./autogen.sh && ./configure --prefix=${CMAKE_CURRENT_BINARY_DIR}
    #
    # For v1.10.0 the following flags are needed (see
    # https://github.com/memkind/memkind/issues/340):
    # GIT_TAG "v1.10.0"
    # BUILD_COMMAND make -j "CXXFLAGS=-Wall -Wextra -Wno-unused-parameter -g3 -fvisibility=hidden -O3 -fPIC -std=c++11" "CFLAGS=-Wall -Wextra -Wundef -Wno-format-zero-length -Wno-tautological-compare -Wno-unused-parameter -Wno-sign-compare -pipe -g3 -fvisibility=hidden -O3 -funroll-loops -fPIC" "LIBS=-lm -pthread -ldl -lnuma"
    #
    # If for some reason master build is broken, revert back to v1.10.0:
    GIT_TAG "master"
    BUILD_COMMAND make -j
    INSTALL_COMMAND ""
)

ExternalProject_Get_Property(memkind-project SOURCE_DIR)
SET(MEMKIND_INCLUDE_DIRS ${SOURCE_DIR}/include PARENT_SCOPE)

ExternalProject_Get_Property(memkind-project BINARY_DIR)
SET(MEMKIND_LIBS_DIRS ${BINARY_DIR}/.libs PARENT_SCOPE)
SET(MEMKIND_LIBS_DIRS ${BINARY_DIR}/.libs)  # current scope
SET(MEMKIND_LIB  "${MEMKIND_LIBS_DIRS}/libmemkind.so.0.0.1" PARENT_SCOPE)

ADD_LIBRARY(memkind SHARED IMPORTED)
SET_PROPERTY(TARGET memkind PROPERTY IMPORTED_LOCATION "${MEMKIND_LIB}")
