include(GoogleTest)

set(test_sources
    bfs_test.cpp
    csr_test.cpp
    hello_test.cpp
    point_interval_pam_container_test.cpp
    # interval_tree_test.cpp
    # temporal_interval_graph_test.cpp
    temporal_graph_api_test.cpp
    temporal_bfs_test.cpp
)

add_executable(run_tests ${test_sources})

target_link_libraries(run_tests
    PRIVATE
        GTest::gtest_main
        gflags
)

gtest_discover_tests(run_tests)