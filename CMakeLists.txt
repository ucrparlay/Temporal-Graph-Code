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
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/AM-tree)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/parlaylib/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party/PAM/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/benchmark)

add_compile_options(
  -g
  -march=native
  -pthread
)

add_link_options(
  -pthread
)

set(KCORE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore/KCore/kcore.cpp)
if(EXISTS ${KCORE_SRC})
  # Add kcore executable
  add_executable(kcore ${KCORE_SRC})

  # Set C++ standard for kcore (using C++17 for compatibility)
  set_target_properties(kcore PROPERTIES
      CXX_STANDARD 17
      CXX_STANDARD_REQUIRED ON
  )

  # Include directories for kcore
  target_include_directories(kcore PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore/external/parlaylib/include
      ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore
  )

  # Compiler flags for kcore
  target_compile_options(kcore PRIVATE
      -Wall
      -Wextra
      -Wno-error=attributes
      -Wno-error=unused-but-set-variable
      -O3
      -mcx16
      -march=native
      -pthread
  )

  # Link libraries for kcore
  target_link_libraries(kcore PRIVATE pthread)

  # Set output directory for kcore to benchmark subdirectory
  set_target_properties(kcore PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/benchmark
  )

  # Add temporal kcore executable
  #add_executable(temporal_kcore benchmark/kcore/KCore/temporal_kcore.cpp)
  add_executable(temporal_kcore ${KCORE_SRC})

  # Set C++ standard for temporal_kcore (using C++17 for compatibility)
  set_target_properties(temporal_kcore PROPERTIES
      CXX_STANDARD 17
      CXX_STANDARD_REQUIRED ON
  )

  # Include directories for temporal_kcore
  target_include_directories(temporal_kcore PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore/external/parlaylib/include
      ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore
  )

  # Compiler flags for temporal_kcore
  target_compile_options(temporal_kcore PRIVATE
      -Wall
      -Wextra
      -Wno-error=attributes
      -Wno-error=unused-but-set-variable
      -O3
      -mcx16
      -march=native
      -pthread
  )

  # Link libraries for temporal_kcore
  target_link_libraries(temporal_kcore PRIVATE pthread)

  # Set output directory for temporal_kcore to benchmark subdirectory
  set_target_properties(temporal_kcore PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/benchmark
  )
else()
  message(WARNING "benchmark/kcore/KCore/kcore.cpp not found; skipping kcore and temporal_kcore targets.")
endif()

# Add convert_to_temporal executable
add_executable(convert_to_temporal benchmark/kcore/KCore/convert_to_temporal.cpp)

# Set C++ standard for convert_to_temporal (using C++17 for compatibility)
set_target_properties(convert_to_temporal PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

# Include directories for convert_to_temporal
target_include_directories(convert_to_temporal PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore/external/parlaylib/include
    ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore
)

# Compiler flags for convert_to_temporal
target_compile_options(convert_to_temporal PRIVATE
    -Wall
    -Wextra
    -Wno-error=attributes
    -Wno-error=unused-but-set-variable
    -O3
    -mcx16
    -march=native
    -pthread
)

# Link libraries for convert_to_temporal
target_link_libraries(convert_to_temporal PRIVATE pthread)

# Set output directory for convert_to_temporal to benchmark subdirectory
set_target_properties(convert_to_temporal PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/benchmark
)

# Add test_converter executable
add_executable(test_converter benchmark/kcore/KCore/test_converter.cpp)
set_target_properties(test_converter PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

# Include directories for test_converter
target_include_directories(test_converter PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore/external/parlaylib/include
    ${CMAKE_CURRENT_SOURCE_DIR}/benchmark/kcore
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Compiler flags for test_converter
target_compile_options(test_converter PRIVATE
    -Wall
    -Wextra
    -Wno-error=attributes
    -Wno-error=unused-but-set-variable
    -O3
    -mcx16
    -march=native
    -pthread
)

# Link libraries for test_converter
target_link_libraries(test_converter PRIVATE pthread)

# Set output directory for test_converter to benchmark subdirectory
set_target_properties(test_converter PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/benchmark
)

add_subdirectory(benchmark)
add_subdirectory(examples)

enable_testing()

add_subdirectory(tests)
