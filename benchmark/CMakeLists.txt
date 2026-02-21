#add_executable(interval_graph_stress interval_graph_stress.cpp)
#target_link_libraries(interval_graph_stress gflags::gflags)

add_executable(interval_graph_bfs bfs/interval_graph_bfs.cpp)
target_link_libraries(interval_graph_bfs gflags::gflags)

add_executable(benchmark benchmark.cpp)
target_link_libraries(benchmark gflags::gflags)