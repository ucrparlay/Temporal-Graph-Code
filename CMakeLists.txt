cmake_minimum_required(VERSION 3.18)

project(
  temporal-graph
  VERSION 0.1
  DESCRIPTION ""
  HOMEPAGE_URL ""
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(third_party/gflags)
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/parlaylib/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/PAM/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/benchmark)

add_compile_options(
  -g
  -O3
  -march=native
)

add_subdirectory(src)

add_executable(bfs benchmark/bfs.cpp)
target_link_libraries(bfs gflags::gflags)
target_link_libraries(bfs temporal_library)

include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
  DOWNLOAD_EXTRACT_TIMESTAMP true
)
FetchContent_MakeAvailable(googletest)
add_subdirectory(tests)
