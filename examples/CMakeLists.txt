add_executable(io io.cpp)
target_link_libraries(io PRIVATE gflags pthread)
target_include_directories(io PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../include
  ${CMAKE_CURRENT_SOURCE_DIR}/..
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/parlaylib/include
)

add_executable(interval_stats interval_stats.cpp)
target_link_libraries(interval_stats PRIVATE gflags pthread)
target_include_directories(interval_stats PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../include
  ${CMAKE_CURRENT_SOURCE_DIR}/..
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/parlaylib/include
)
