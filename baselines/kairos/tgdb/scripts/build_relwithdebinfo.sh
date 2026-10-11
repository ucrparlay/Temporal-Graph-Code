#! /bin/bash

set -euo pipefail

main() {
    export CC="clang"
    export CXX="clang++"
    export MAKEFLAGS="-j$(nproc)"
    cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
          -DCMAKE_BUILD_TYPE=RelWithDebInfo \
          -Hsrc \
          -Bbuild
    cmake --build build
}

main
