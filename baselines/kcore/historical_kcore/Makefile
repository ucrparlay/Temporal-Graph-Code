# Makefile for the historical k-core online baseline.
#
# The baseline reuses the project's benchmark IO
# (benchmark/algorithms/bench_common.h), which depends on:
#   * parlay  -- header-only (third_party/parlaylib/include)
#   * gflags  -- a STATIC library built by the top-level CMake project
#
# gflags is not a system library here; it is generated under the CMake build
# directory. So build the CMake project once before using this Makefile:
#
#   (cd ../../.. && cmake -S . -B build && \
#        cmake --build build --target gflags_nothreads_static)
#
# Then just run `make` in this directory. Override the build dir if needed:
#   make BUILD=/path/to/your/cmake/build

ROOT  := ../../..
BUILD ?= $(ROOT)/build

CXX   ?= g++

# Same include set the CMake benchmark targets use (see compile_commands.json).
INCLUDES := \
  -I$(ROOT) \
  -I$(ROOT)/third_party/AM-tree \
  -I$(ROOT)/third_party/parlaylib/include \
  -I$(ROOT)/third_party/PAM/include \
  -I$(ROOT)/include \
  -I$(ROOT)/benchmark \
  -I$(BUILD)/third_party/gflags/include

CXXFLAGS := -O3 -DNDEBUG -g -std=c++20 -march=native -pthread -mcx16 \
            -Wall -Wextra -DGFLAGS_IS_A_DLL=0 $(INCLUDES)

LDFLAGS := -pthread

# Locate the gflags static archive produced by the CMake build.
GFLAGS_LIB := $(shell find $(BUILD)/third_party/gflags -name 'libgflags*.a' 2>/dev/null | head -n1)

TARGET := historical_kcore_baseline
SRC    := baseline.cpp

$(TARGET): $(SRC)
	@test -n "$(GFLAGS_LIB)" || { \
	  echo "ERROR: gflags static lib not found under $(BUILD)."; \
	  echo "       Build the CMake project first:"; \
	  echo "       (cd $(ROOT) && cmake -S . -B build && \\"; \
	  echo "            cmake --build build --target gflags_nothreads_static)"; \
	  exit 1; }
	$(CXX) $(CXXFLAGS) $(SRC) -o $@ $(GFLAGS_LIB) $(LDFLAGS)

clean:
	rm -f $(TARGET)

.PHONY: clean
