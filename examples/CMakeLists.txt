add_executable(io io.cpp)
target_link_libraries(io gflags::gflags)

add_executable(interval_stats interval_stats.cpp)
target_link_libraries(interval_stats gflags::gflags)
