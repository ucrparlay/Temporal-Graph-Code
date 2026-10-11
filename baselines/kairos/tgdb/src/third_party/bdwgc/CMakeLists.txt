CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(bdwgc-project
    GIT_REPOSITORY "git@github.com:ivmai/bdwgc.git"
    GIT_TAG "v8.0.4"
    PREFIX ${CMAKE_CURRENT_BINARY_DIR}
    BUILD_IN_SOURCE 1
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ./autogen.sh && ./configure --enable-cplusplus --prefix=${CMAKE_CURRENT_BINARY_DIR}
    BUILD_COMMAND make -j && make check
    INSTALL_COMMAND ""
)

ExternalProject_Get_Property(bdwgc-project SOURCE_DIR)
SET(BDWGC_INCLUDE_DIRS ${SOURCE_DIR}/include PARENT_SCOPE)

ExternalProject_Get_Property(bdwgc-project BINARY_DIR)
SET(BDWGC_LIBS_DIRS ${BINARY_DIR}/.libs PARENT_SCOPE)
SET(BDWGC_LIBS_DIRS ${BINARY_DIR}/.libs)  # current scope
SET(BDWGC_LIB  "${BDWGC_LIBS_DIRS}/libgc.so" PARENT_SCOPE)

ADD_LIBRARY(bdwgc SHARED IMPORTED)
SET_PROPERTY(TARGET bdwgc PROPERTY IMPORTED_LOCATION "${BDWGC_LIB}")
