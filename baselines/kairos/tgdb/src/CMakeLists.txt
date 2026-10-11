CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

PROJECT(tgdb C CXX)
SET(TGDB_VERSION_MAJOR 0)
SET(TGDB_VERSION_MINOR 1)
SET(TGDB_VERSION_PATCH 0)
SET(CMAKE_CXX_STANDARD 20)

# Custom cmake modules.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# Set default build type.
IF(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  MESSAGE(STATUS "No build type selected, defaulting to RelWithDebInfo")
  SET(CMAKE_BUILD_TYPE RelWithDebInfo)
ENDIF()

# Flags common to all builds.
# NOTE: -DCILK is used by ligra and pbbs.
# NOTE: -DLONG is used by ligra to specify that vertice numbers are 64-bit.
# NOTE: -DEDGELONG is used by ligra to specify that edge numbers are 64-bit.
# NOTE: -DUSE_PBBS_SYMBOLS is to avoid redefining the same symbols in both ligra
# and pbbs's sequence.h and utils.h. The *correct* long-term solution for this
# is to have ligra import pbbs as a library and remove the copy-pasta in ligra.
# NOTE: openmp is used by stxxl.
# NOTE: Recommended jemalloc flags:
#   https://github.com/gperftools/gperftools/blob/master/README
#
# TODO: maybe use -D_GLIBCXX_PARALLEL for libstdc++ parallel mode?
# TODO: Fix the root causes for "sign-compare", "unused-variable" and
# "reorder" on ligra, instead of disabling the warnings here.
# TODO: unused-function / unused-parameter are silencing warnings in pbbs, we
# should instead just fix those directly in the library.
# TODO: Ligra and pbbs share a lot of copy-pasta code in their respective
# utils.h and sequence.h files, including the exact same macro definitions. For
# now, disabling "macro-redefined" warning, but the long-term fix should be to
# cleanup the libraries, and establish the apropriate explicit dependencies in
# there.
# TODO: cilkrts -Wmismatched-tags
# TODO: -Wno-source-uses-cilk-plus https://github.com/wsmoses/Tapir-LLVM/issues/90
# TODO: put back -Werror after the new Tapir toolchain stops complaining about pbbs optimizations
SET(CMAKE_CXX_FLAGS_COMMON
    "-std=c++20 \
    -march=native \
    -mtune=native \
    -DCILK \
    -DGLIBCXX_PARALLEL \
    -DWEIGHTED_TEMPORAL \
    -DUSE_PBBS_SYMBOLS \
    -fcilkplus \
    -fopenmp \
    -fno-builtin-malloc \
    -fno-builtin-calloc \
    -fno-builtin-realloc \
    -fno-builtin-free \
    -Wall \
    -Wextra \
    -Wno-deprecated \
    -Wno-macro-redefined \
    -Wno-mismatched-tags \
    -Wno-reorder \
    -Wno-sign-compare \
    -Wno-source-uses-cilk-plus \
    -Wno-unused-function \
    -Wno-unused-parameter \
    -I/home/pinhuanw/miniconda3/include \
    -Wno-unused-variable")
    # -DEDGELONG  # use this if you can have more than 2B edges
    # -DLONG      # use this if you can have more than 2B vertices

# NOTE: for leaksanitizer, run binary with ASAN_OPTIONS=detect_leaks=1 ./binary
# https://clang.llvm.org/docs/AddressSanitizer.html
SET(CMAKE_CXX_FLAGS_DEBUG
    "${CMAKE_CXX_FLAGS_DEBUG} \
    ${CMAKE_CXX_FLAGS_COMMON} \
    -Wno-pass-failed \
    -g \
    -DNDEBUG \
    -O0 \
    -gdwarf \
    -ggdb3")
#    -O0 \
#    -DNDEBUG \
#    -DPERF_DEBUG \
#    -fsanitize=cilk \  # cilk race detection
#    -fdetach)  # unsupported on latest Tapir?
#
# ASAN config:
# -fsanitize=address \
# -fno-optimize-sibling-calls \
# -fsanitize-address-use-after-scope \
# -fno-omit-frame-pointer
#
# Other configs at http://www.stablecoder.ca/2018/02/01/analyzer-build-types.html

# TODO: use -O3 instead of default -O2 for release?
SET(CMAKE_CXX_FLAGS_RELEASE
    "${CMAKE_CXX_FLAGS_RELEASE} \
    ${CMAKE_CXX_FLAGS_COMMON}")
SET(CMAKE_CXX_FLAGS_RELWITHDEBINFO
    "${CMAKE_CXX_FLAGS_RELWITHDEBINFO} \
    ${CMAKE_CXX_FLAGS_COMMON}")

# Export compilation DB (used by YCM and ICWYU).
SET(CMAKE_EXPORT_COMPILE_COMMANDS ON)
SET(CMAKE_INCLUDE_HEADERS_IN_COMPILE_COMMANDS ON)

# Boost libs: histogram
SET(Boost_USE_STATIC_LIBS OFF)
SET(Boost_USE_MULTITHREADED ON)
SET(Boost_USE_STATIC_RUNTIME OFF)
FIND_PACKAGE(Boost 1.74.0 REQUIRED COMPONENTS)


# ====== include-what-you-use ======
# NOTE: It is still in experimental state, with little support to modern C++.
#find_package(PythonInterp)
#find_program(iwyu_tool_path NAMES iwyu_tool.py)
#if (iwyu_tool_path AND PYTHONINTERP_FOUND)
#  add_custom_target(iwyu
#    pst      # Remove ALL if you don't iwyu to be run by default.
#    COMMAND "${PYTHON_EXECUTABLE}" "${iwyu_tool_path}" -p "${CMAKE_BINARY_DIR}"
#    COMMENT "Running include-what-you-use tool"
#    VERBATIM
#  )
#endif()
# ====== include-what-you-use ======

#ADD_SUBDIRECTORY(third_party/bdwgc)  # unused
ADD_SUBDIRECTORY(third_party/cilkrtslocal)
ADD_SUBDIRECTORY(third_party/googlebenchmark)
ADD_SUBDIRECTORY(third_party/googlelog)
ADD_SUBDIRECTORY(third_party/googletest)
#ADD_SUBDIRECTORY(third_party/libcuckoo)  # unused
ADD_SUBDIRECTORY(third_party/ligra)
ADD_SUBDIRECTORY(third_party/memkind)
ADD_SUBDIRECTORY(third_party/pbbs)
ADD_SUBDIRECTORY(third_party/prometheus)
ADD_SUBDIRECTORY(third_party/stxxl)

# Need to include dirs from parent scope.
INCLUDE_DIRECTORIES(${CMAKE_CURRENT_BINARY_DIR})
INCLUDE_DIRECTORIES(.)
#INCLUDE_DIRECTORIES(${BDWGC_INCLUDE_DIRS})  # unused
INCLUDE_DIRECTORIES(
    ${CMAKE_CURRENT_SOURCE_DIR}/compat
    ${CILKRTS_INCLUDE_DIRS}
)
include_directories(BEFORE SYSTEM
    "$ENV{HOME}/local/include"
)
include_directories(BEFORE
    "$ENV{HOME}/miniconda3/include"
)
INCLUDE_DIRECTORIES(${GBENCH_INCLUDE_DIRS})
INCLUDE_DIRECTORIES(${GLOG_INCLUDE_DIRS})
INCLUDE_DIRECTORIES(${GTEST_INCLUDE_DIRS})
#INCLUDE_DIRECTORIES(${LIBCUCKOO_INCLUDE_DIRS})  # unused
INCLUDE_DIRECTORIES(${LIGRA_INCLUDE_DIRS})
INCLUDE_DIRECTORIES(${MEMKIND_INCLUDE_DIRS})
INCLUDE_DIRECTORIES(${PBBS_INCLUDE_DIRS})
INCLUDE_DIRECTORIES(${PROMETHEUS_INCLUDE_DIRS_CORE})
INCLUDE_DIRECTORIES(${PROMETHEUS_INCLUDE_DIRS_PULL})
#INCLUDE_DIRECTORIES(${PROMETHEUS_INCLUDE_DIRS_PUSH})  # unused
INCLUDE_DIRECTORIES(${STXXL_INCLUDE_DIRS})

# Need to link dirs from parent scope.
#LINK_DIRECTORIES(${BDWGC_LIBS_DIRS})  # unused
LINK_DIRECTORIES(${CILKRTS_LIBS_DIRS})
LINK_DIRECTORIES(${GBENCH_LIBS_DIRS})
LINK_DIRECTORIES(${GLOG_LIBS_DIRS})
LINK_DIRECTORIES(${MEMKIND_LIBS_DIRS})
LINK_DIRECTORIES(${PROMETHEUS_LIBS_DIRS})
LINK_DIRECTORIES(${STXXL_LIBS_DIRS})

ENABLE_TESTING()
ADD_SUBDIRECTORY(apps)
ADD_SUBDIRECTORY(benchmarks)
#ADD_SUBDIRECTORY(client)
ADD_SUBDIRECTORY(core)
ADD_SUBDIRECTORY(generators)
ADD_SUBDIRECTORY(temporal_ligra)
ADD_SUBDIRECTORY(proto)
ADD_SUBDIRECTORY(server)
ADD_SUBDIRECTORY(stats)
ADD_SUBDIRECTORY(store)
ADD_SUBDIRECTORY(tests)
