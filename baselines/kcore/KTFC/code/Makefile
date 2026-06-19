# Build the KTFC (k,t,f)-core baseline executables.
#
# The graph readers were adapted (see our_graph_io.h) to consume this project's
# native binary ".bin" temporal graphs as well as the legacy "u v t" text.
#
# NOTE: kept at -std=c++17 on purpose. The published KTFC sources declare global
# symbols (e.g. `last`) that clash with C++20's std::chrono::last under
# `using namespace std::chrono`, so C++20 fails to compile.

CXX      ?= g++
CXXFLAGS ?= -O3 -std=c++17 -w

# Graph-reading binaries (use our_graph_io.h).
GRAPH_BINS = buildCFI-advanced buildCFI-baseline query-baseline query-index \
             kcore_align
# Index/post-processing binaries (read ../result/CFI_*, not the graph).
OTHER_BINS = skyline-baseline skyline-index computeF

BINS = $(GRAPH_BINS) $(OTHER_BINS)

all: $(BINS)

$(GRAPH_BINS): %: %.cpp our_graph_io.h
	$(CXX) $(CXXFLAGS) $< -o $@

$(OTHER_BINS): %: %.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

clean:
	rm -f $(BINS)

.PHONY: all clean
