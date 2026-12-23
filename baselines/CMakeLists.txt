set(AMTREE_ROOT
    "${PROJECT_SOURCE_DIR}/third_party/AM-tree"
)

set(AMTREE_SRC
    "${CMAKE_CURRENT_SOURCE_DIR}/am-tree/am_tree_pc.cpp"
)

foreach(model IN ITEMS timestamp interval)
    string(TOUPPER "${model}" MODEL_UPPER)
    add_executable(am_tree_pc_${model} "${AMTREE_SRC}")
    target_compile_definitions(am_tree_pc_${model} PRIVATE
        PERSISTENT
        "PC_MODEL_${MODEL_UPPER}"
    )
    target_include_directories(am_tree_pc_${model} PRIVATE "${AMTREE_ROOT}")
    set_target_properties(am_tree_pc_${model} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
endforeach()

add_executable(oec_pc oec_forest/oec_pc.cpp)

add_executable(run_tglib_ea tglib/run_tglib_ea.cpp)
target_link_libraries(run_tglib_ea gflags::gflags)
target_include_directories(run_tglib_ea PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/tglib/tglib_cpp/src"
)
