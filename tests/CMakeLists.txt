include(GoogleTest)

add_executable(bfs_test bfs_test.cpp)
target_link_libraries(bfs_test temporal_library GTest::gtest_main)
gtest_discover_tests(bfs_test)

add_executable(hello_test hello_test.cpp)
target_link_libraries(hello_test temporal_library GTest::gtest_main)
gtest_discover_tests(hello_test)

