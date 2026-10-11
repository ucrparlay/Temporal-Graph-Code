#!/bin/bash

set -euo pipefail

main() {
    #!/bin/bash
    export CC=/opt/opencilk-3/bin/clang
    export CXX=/opt/opencilk-3/bin/clang++
    export PATH=/opt/opencilk-3/bin:$PATH
    export CXXFLAGS="-I$HOME/local/include ${CXXFLAGS:-}"
    export CMAKE_PREFIX_PATH="$CONDA_PREFIX"
    export CMAKE_LIBRARY_PATH="$CONDA_PREFIX/lib"
    export CMAKE_INCLUDE_PATH="$CONDA_PREFIX/include"
    # Dependencies for Autoconf-based projects (memkind)
    export CPPFLAGS="-I$HOME/miniconda3/include ${CPPFLAGS:-}"
    export LDFLAGS="-L$HOME/miniconda3/lib ${LDFLAGS:-}"
    export MAKEFLAGS="-j$(nproc)"

    # Conda dependencies: omp.h, libomp.so, Boost, jemalloc, etc.
    export CPATH="$CONDA_PREFIX/include:${CPATH:-}"
    export LIBRARY_PATH="$CONDA_PREFIX/lib:${LIBRARY_PATH:-}"
    export LD_LIBRARY_PATH="$CONDA_PREFIX/lib:${LD_LIBRARY_PATH:-}"

    cmake \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$CC" \
        -DCMAKE_CXX_COMPILER="$CXX" \
        -DCMAKE_PREFIX_PATH="$CONDA_PREFIX" \
        -DCMAKE_INCLUDE_PATH="$CONDA_PREFIX/include" \
        -DCMAKE_LIBRARY_PATH="$CONDA_PREFIX/lib" \
        -S src \
        -B build

    # Build the third-party ExternalProjects first.
    cmake --build build --target ligra -j1
    cmake --build build --target pbbs -j1

    # Build the entire project (default target = all).
    cmake --build build -j"$(nproc)"
}

main