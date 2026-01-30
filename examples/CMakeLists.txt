
find_path(GFLAGS_INCLUDE_DIR gflags/gflags.h)
find_library(GFLAGS_LIBRARY gflags)
if (NOT GFLAGS_INCLUDE_DIR OR NOT GFLAGS_LIBRARY)
  message(FATAL_ERROR "gflags not found. Install gflags-devel or set GFLAGS_INCLUDE_DIR/GFLAGS_LIBRARY.")
endif()

add_executable(io io.cpp)
target_link_libraries(io ${GFLAGS_LIBRARY} pthread)
target_include_directories(io PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../include
                                      ${CMAKE_CURRENT_SOURCE_DIR}/..
                                      ${GFLAGS_INCLUDE_DIR}
                                      ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/gflags/include
                                      ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/parlaylib/include)

add_executable(interval_stats interval_stats.cpp)
target_link_libraries(interval_stats ${GFLAGS_LIBRARY} pthread)
target_include_directories(interval_stats PRIVATE
                                          ${CMAKE_CURRENT_SOURCE_DIR}/../include
                                          ${CMAKE_CURRENT_SOURCE_DIR}/..
                                          ${GFLAGS_INCLUDE_DIR}
                                          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/parlaylib/include)
