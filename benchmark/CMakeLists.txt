
add_executable(bfs bfs.cpp)
target_link_libraries(bfs gflags::gflags)
target_link_libraries(bfs temporal_library)

add_executable(connectivity connectivity.cpp)
target_link_libraries(connectivity gflags::gflags)


add_executable(interval_graph_stress interval_graph_stress.cpp)
target_link_libraries(interval_graph_stress gflags::gflags)
target_link_libraries(interval_graph_stress temporal_library)
target_compile_options(interval_graph_stress PRIVATE -O3)
