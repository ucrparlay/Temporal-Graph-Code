# TGDB
An in-memory temporal graph analytics system in C++.

## Overview

All the code is built with [CMake](https://cmake.org/). Most of the dependencies are managed with CMake too.

### Dependencies
- [jemalloc](https://github.com/jemalloc/jemalloc)
- [libtool](https://www.gnu.org/software/libtool/)
- Logging: [Google's `glog`](https://github.com/google/glog)
- Unit Tests: [Google Test](https://github.com/google/googletest)
- Micro-benchmarks: [Google Benchmark](https://github.com/google/benchmark)
- Client/Server: [Protocol Buffers](https://github.com/protocolbuffers/protobuf) and [gRPC](https://github.com/grpc/)
- Code formatting: [`clang-format`](http://clang.llvm.org/docs/ClangFormat.html)
- Code linter: [`clang-tidy`](http://clang.llvm.org/extra/clang-tidy/)
- Parallelism: [`Cilk`](http://cilk.mit.edu/).
- Histogram and Accumulators: [boost](https://www.boost.org/doc/libs/develop/libs/histogram/doc/html/index.html)

#### Additional Dependencies for Optane PMEM and running experiments on single NUMA socket
- [numactl](https://github.com/numactl/numactl)
- [memkind](http://github.com/memkind/memkind)

### Code Style
Follows [Google's C++ Style Guide](https://google.github.io/styleguide/cppguide.html), which is also enforced by [`clang-format`](http://clang.llvm.org/docs/ClangFormat.html).

## Building and Running



```bash
# export LD_LIBRARY_PATH="$CONDA_PREFIX/lib:$LD_LIBRARY_PATH"
# Building.
./scripts/build_debug.sh           # build the code in debug mode
./scripts/build_release.sh         # build the code in release mode
./scripts/build_relwithdebinfo.sh  # build the code in release mode with debug symbols included

# Running.
./build/core/pst_test                              # run a test
(cd build && make test)                            # run all the tests
./build/core/pst_bench_query                       # run a benchmark
./scripts/run_bench.sh build/core/pst_bench_query  # run a benchmark with CPU scaling disabled
./build/server/server                              # start the server (in another window)
./build/client/client                              # start the client
cat /tmp/client.INFO                               # view the client's logs

# Formatting and Linting.
clang-format -i src/server/server.cc                            # format a file
find src -name '*.cc' -o -name '*.h' | xargs clang-format -i    # format all files
./scripts/run_clang_tidy.sh src/server/server.cc                # lint a file
./scripts/run_clang_tidy.sh $(find src -name '*.cc')            # lint all files
```

## Dependencies
Install dependencies in the following order:

### Ubuntu 20.04 packages

```
sudo apt update &&
sudo apt install -y \
  autoconf \
  automake \
  build-essential \
  cmake \
  curl \
  g++ \
  libc-ares-dev \
  libcurl4-openssl-dev \
  libc++-dev \
  libc++abi-dev \
  libjemalloc-dev \
  libjemalloc2 \
  libnuma-dev \
  libre2-dev \
  libssl-dev \
  libtool \
  make \
  numactl \
  wget \
  zlib1g-dev

# Optional (code formatting):
sudo apt install -y clang-format clang-tidy
```

### boost

```
sudo apt-get install software-properties-common  # needed if running this from Docker
sudo -E add-apt-repository ppa:mhier/libboost-latest
sudo apt update
sudo apt install libboost1.74-dev
```

### Tapir toolchain clang (with opencilk and openmp)

For Ubuntu 20.04, can just install a prebuilt binary by following instructions at https://www.opencilk.org/doc/users-guide/install/#installing-using-a-shell-archive.

Another option is to build from source:

```
# Tapir toolchain with opencilk:
git clone -b opencilk/v1.1 https://github.com/OpenCilk/infrastructure
infrastructure/tools/get $(pwd)/opencilk
infrastructure/tools/build $(pwd)/opencilk $(pwd)/opencilk/build

# Add Tapir clang/clang++ to your $PATH, e.g., mine is set in .profile:
# Tapir clang
# export PATH="$HOME/opencilk/build/bin:$PATH"
# Use it in the current session:
source .profile  # or .bashrc, or whatever makes sense to your env 

# OpenMP for Tapir toolchain:
cd opencilk/openmp
mkdir build && cd build/
cmake -DCMAKE_C_COMPILER=clang \
      -DCMAKE_CXX_COMPILER=clang++ ..
# alternatively: g++ v8 or earlier is required for nvcc (I happen to have a GPU with CUDA 11 on one of my boxes)
cmake -DCMAKE_C_COMPILER=clang \
      -DCMAKE_CXX_COMPILER=clang++ \
      -DLIBOMPTARGET_NVPTX_ALTERNATE_HOST_COMPILER=/usr/bin/g++-8 ..
make -j$(nproc)
sudo make -j$(nproc) install
sudo ldconfig
```

### gRPC with protobuf

```
cd /tmp
git clone --recursive -b "v1.36.4" git@github.com:grpc/grpc.git
cd grpc/

# protobuf build + install:
cd third_party/protobuf
./autogen.sh
./configure
make -j$(nproc)
sudo make install
sudo ldconfig
make clean

cd ../..  # back to grpc root folder
mkdir -p cmake/build && cd cmake/build
cmake ../.. \
  -DBUILD_SHARED_LIBS=ON \
  -DgRPC_INSTALL=ON \
  -DgRPC_BUILD_GRPC_CPP_PLUGIN=ON \
  -DgRPC_BUILD_GRPC_NODE_PLUGIN=ON
make -j$(nproc)
sudo make install
sudo ldconfig
```

## Acknowledgements

Minimal C++ setup forked from https://github.com/ucbrise/cpp_project_template.

## TODO
- [x] Single-thread static Priority Search Tree (PST)
- [x] Benchmarks for CPU time to build and time to query
- [x] Parallel implementation of static PST build
- [x] Parallel implementation of static PST query (use cilk_reducer)
- [x] External memory static PST (single B+-Tree)
- [ ] External memory dynamic PST (multiple weight-balanced B-Trees)
- [x] Synthetic graph generator for temporal graphs (poisson for inter-arrival times, lognormal for vertex ids)
- [x] Query workload
- [x] LinkBench: gRPC API for LinkStore
- [x] LinkBench: gRPC API for NodeStore
- [ ] Graph API with indexes on nodes and edges: needed for LinkBench and other use cases.
- [ ] Benchmark against an implementation using PAM's 2D range trees.
- [ ] (nit) Extract out common virtual interface for internal and external PST implementations.
- [ ] Add docs for how to generate synthetic datasets.
- [ ] Package as a Docker container.
