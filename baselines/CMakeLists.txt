set(AMTREE_CXX
    "/opt/rh/gcc-toolset-14/root/usr/bin/g++"
    CACHE FILEPATH "C++ compiler for AM-tree"
)

set(AMTREE_ROOT
    "${PROJECT_SOURCE_DIR}/third_party/AM-tree"
)

set(AMTREE_SRC
    "${CMAKE_CURRENT_SOURCE_DIR}/am-tree/am_tree_pc.cpp"
)

if(NOT EXISTS "${AMTREE_CXX}")
    message(FATAL_ERROR "AM-tree compiler not found: ${AMTREE_CXX}")
endif()

foreach(model IN ITEMS timestamp interval)

    string(TOUPPER "${model}" MODEL_UPPER)

    set(AMTREE_BIN
        "${CMAKE_CURRENT_BINARY_DIR}/am_tree_pc_${model}"
    )

    add_custom_command(
        OUTPUT "${AMTREE_BIN}"

        COMMAND "${AMTREE_CXX}"
            -std=c++20
            -O3
            -march=native
            -DPERSISTENT
            "-DPC_MODEL_${MODEL_UPPER}"
            "-I${AMTREE_ROOT}"
            "${AMTREE_SRC}"
            -o "${AMTREE_BIN}"

        DEPENDS
            "${AMTREE_SRC}"
            "${AMTREE_ROOT}/am_tree_lazy.h"
            "${AMTREE_ROOT}/am_tree_strict.h"

        COMMENT "Building AM-tree PC (${model})"
        VERBATIM
    )

    add_custom_target(am_tree_pc_${model} ALL
        DEPENDS "${AMTREE_BIN}"
    )

endforeach()

add_executable(oec_pc oec_forest/oec_pc.cpp)

add_executable(run_tglib_ea tglib/run_tglib_ea.cpp)
target_link_libraries(run_tglib_ea gflags::gflags)
target_include_directories(run_tglib_ea PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/tglib/tglib_cpp/src"
)