enable_testing()

add_executable(run
  bfs_test.cpp
  hello_test.cpp
)

target_link_libraries(run temporal_library)
target_link_libraries(run gmock gtest gtest_main)
