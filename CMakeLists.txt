cmake_minimum_required(VERSION 3.18)

project(
  temporal-graph
  VERSION 0.1
  DESCRIPTION ""
  HOMEPAGE_URL ""
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(third_party/gflags)

# Set C++ standard for GoogleTest before adding it
set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard for GoogleTest")
set(CMAKE_CXX_STANDARD_REQUIRED ON CACHE BOOL "Require C++17 for GoogleTest")
add_subdirectory(third_party/googletest)
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/parlaylib/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/PAM/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/benchmark)

add_compile_options(
  -g
  # -O3
  -march=native
  -pthread
)

add_link_options(
  -pthread
)

add_subdirectory(benchmark)
add_subdirectory(examples)

enable_testing()

add_subdirectory(tests)
