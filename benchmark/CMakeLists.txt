
add_executable(bfs bfs.cpp)
target_link_libraries(bfs gflags::gflags)
target_link_libraries(bfs temporal_library)

add_executable(connectivity connectivity.cpp)
target_link_libraries(connectivity gflags::gflags)
