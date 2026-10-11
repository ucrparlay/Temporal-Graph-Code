# Resources:
#   - http://cilk.mit.edu
#   - http://github.com/jemalloc/jemalloc/wiki/Getting-Started
#   - http://github.mit.edu/jshun/pbbs
CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

#FILE(GLOB CORE_HDR_FILES "*.h")

# Core library - header only (works on both ubuntu and OSX)
ADD_LIBRARY(core INTERFACE)
TARGET_INCLUDE_DIRECTORIES(core INTERFACE .)
ADD_DEPENDENCIES(core
    # internal deps
    stats

    # 3rd party deps
    cilkrts-project
    googlelog-project
    memkind-project
    stxxl-project
)

TARGET_LINK_LIBRARIES(core INTERFACE
    dl
   # jemalloc
#    tbb
#    ${BDWGC_LIB}   # GC for C/C++.

    # 3rd party static libs
    ${CILKRTS_LIB}
    ${GLOG_LIB}
    ${MEMKIND_LIB}
    ${STXXL_LIB}
)
