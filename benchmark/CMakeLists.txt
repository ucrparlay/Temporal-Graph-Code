#add_executable(interval_graph_stress interval_graph_stress.cpp)
#target_link_libraries(interval_graph_stress gflags::gflags)

add_executable(interval_graph_bfs bfs/interval_graph_bfs.cpp)
target_link_libraries(interval_graph_bfs gflags::gflags)

add_executable(benchmark benchmark.cpp)
target_link_libraries(benchmark gflags::gflags)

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

add_executable(bench_temporal_kcore_hb algorithms/temporal_kcore_hb.cpp)
target_link_libraries(bench_temporal_kcore_hb gflags::gflags)

add_executable(ts_range algorithms/ts_range.cpp)

# Static baseline algorithms (pre-extracted CSR, algorithm-only timing)
add_executable(static_bfs algorithms/static/static_bfs.cpp)
target_link_libraries(static_bfs gflags::gflags)

add_executable(static_pagerank algorithms/static/static_pagerank.cpp)
target_link_libraries(static_pagerank gflags::gflags)

add_executable(static_sssp algorithms/static/static_sssp.cpp)
target_link_libraries(static_sssp gflags::gflags)

add_executable(static_cc algorithms/static/static_cc.cpp)
target_link_libraries(static_cc gflags::gflags)

add_executable(static_kcore algorithms/static/static_kcore.cpp)
target_link_libraries(static_kcore gflags::gflags)

add_executable(static_kcore_hb algorithms/static/static_kcore_hb.cpp)
target_link_libraries(static_kcore_hb gflags::gflags)


add_executable(interval_bfs algorithms/interval/interval_bfs.cpp)
target_link_libraries(interval_bfs gflags::gflags)

add_executable(interval_cc algorithms/interval/interval_cc.cpp)
target_link_libraries(interval_cc gflags::gflags)

add_executable(interval_kcore algorithms/interval/interval_kcore.cpp)
target_link_libraries(interval_kcore gflags::gflags)

add_executable(interval_pagerank algorithms/interval/interval_pagerank.cpp)
target_link_libraries(interval_pagerank gflags::gflags)

add_executable(interval_sssp algorithms/interval/interval_sssp.cpp)
target_link_libraries(interval_sssp gflags::gflags)