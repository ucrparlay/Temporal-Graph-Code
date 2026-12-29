#add_executable(interval_graph_stress interval_graph_stress.cpp)
#target_link_libraries(interval_graph_stress gflags::gflags)

#add_executable(interval_graph_bfs tools/interval_graph_bfs.cpp)
#target_link_libraries(interval_graph_bfs gflags::gflags)

add_executable(benchmark drivers/benchmark.cpp)
target_link_libraries(benchmark gflags::gflags)

add_executable(temporal_kcore_hb algorithms/temporal/temporal_kcore_hb.cpp)
target_link_libraries(temporal_kcore_hb gflags::gflags)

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


add_executable(temporal_bfs algorithms/temporal/temporal_bfs.cpp)
target_link_libraries(temporal_bfs gflags::gflags)

add_executable(temporal_cc algorithms/temporal/temporal_cc.cpp)
target_link_libraries(temporal_cc gflags::gflags)

add_executable(temporal_kcore algorithms/temporal/temporal_kcore.cpp)
target_link_libraries(temporal_kcore gflags::gflags)

add_executable(temporal_pagerank algorithms/temporal/temporal_pagerank.cpp)
target_link_libraries(temporal_pagerank gflags::gflags)

add_executable(run_benchmarks drivers/run_benchmarks.cpp)
target_link_libraries(run_benchmarks gflags::gflags)

add_executable(run drivers/run_interval.cpp)
target_link_libraries(run gflags::gflags)

add_executable(run_cc drivers/run_cc.cpp)
target_link_libraries(run_cc gflags::gflags)

add_executable(run_scc drivers/run_scc.cpp)
target_link_libraries(run_scc gflags::gflags)


add_executable(run_kcore_query drivers/run_kcore_query.cpp)
target_link_libraries(run_kcore_query gflags::gflags)


add_executable(index_size drivers/index_size_ours.cpp)
target_link_libraries(index_size gflags::gflags)

add_executable(run_pc drivers/run_pc.cpp)
target_link_libraries(run_pc gflags::gflags)

add_executable(run_earliest_arrival drivers/run_earliest_arrival.cpp)
target_link_libraries(run_earliest_arrival gflags::gflags)


add_executable(run_ttc drivers/run_ttc.cpp)
target_link_libraries(run_ttc gflags::gflags)