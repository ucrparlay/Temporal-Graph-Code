add_executable(interval_graph_stress interval_graph_stress.cpp)
target_link_libraries(interval_graph_stress gflags::gflags)

add_executable(interval_graph_bfs interval_graph_bfs.cpp)
target_link_libraries(interval_graph_bfs gflags::gflags)

add_executable(benchmark benchmark.cpp)
target_link_libraries(benchmark gflags::gflags)

# Temporal timestamp graph algorithm benchmarks
add_executable(temporal_bfs algorithms/temporal_bfs.cpp)
target_link_libraries(temporal_bfs gflags::gflags)

add_executable(temporal_pagerank algorithms/temporal_pagerank.cpp)
target_link_libraries(temporal_pagerank gflags::gflags)

add_executable(temporal_sssp algorithms/temporal_sssp.cpp)
target_link_libraries(temporal_sssp gflags::gflags)

add_executable(temporal_cc algorithms/temporal_cc.cpp)
target_link_libraries(temporal_cc gflags::gflags)

add_executable(bench_temporal_kcore algorithms/temporal_kcore.cpp)
target_link_libraries(bench_temporal_kcore gflags::gflags)

add_executable(ts_range algorithms/ts_range.cpp)
#add_executable(interval_graph_stress interval_graph_stress.cpp)
#target_link_libraries(interval_graph_stress gflags::gflags)

add_executable(interval_graph_bfs bfs/interval_graph_bfs.cpp)
target_link_libraries(interval_graph_bfs gflags::gflags)

add_executable(benchmark benchmark.cpp)
target_link_libraries(benchmark gflags::gflags)
