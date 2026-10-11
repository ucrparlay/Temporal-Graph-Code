CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

SET(DEPS
  core

  # 3rd party projects.
  cilkrts-project
  googlebenchmark-project
  stxxl-project
)
SET(LIBS
  core
  pthread

  # 3rd party static libs.
  ${GBENCH_LIB}
  ${CILKRTS_LIB}
  ${STXXL_LIB}
)

# ====================================================
# General-purpose benchmarks
# ====================================================
ADD_EXECUTABLE(sortparallel_bench SortParallel_bench.cc)
ADD_DEPENDENCIES(sortparallel_bench ${DEPS})
TARGET_LINK_LIBRARIES(sortparallel_bench ${LIBS})

ADD_EXECUTABLE(nthelementparallel_bench NthElementParallel_bench.cc)
ADD_DEPENDENCIES(nthelementparallel_bench ${DEPS})
TARGET_LINK_LIBRARIES(nthelementparallel_bench ${LIBS})

ADD_EXECUTABLE(find_median find_median.cc)
ADD_DEPENDENCIES(find_median ${DEPS})
TARGET_LINK_LIBRARIES(find_median ${LIBS})

ADD_EXECUTABLE(array_copy array_copy.cc)
ADD_DEPENDENCIES(array_copy ${DEPS})
TARGET_LINK_LIBRARIES(array_copy ${LIBS})

# ====================================================
# Benchmarks for our own "creations" :)
# ====================================================
ADD_EXECUTABLE(temporalgraph_build_simplified TemporalGraph_build_simplified.cc)
ADD_DEPENDENCIES(temporalgraph_build_simplified ${DEPS})
TARGET_LINK_LIBRARIES(temporalgraph_build_simplified ${LIBS})

ADD_EXECUTABLE(temporalgraphv2_build_simplified TemporalGraphV2_build_simplified.cc)
ADD_DEPENDENCIES(temporalgraphv2_build_simplified ${DEPS})
TARGET_LINK_LIBRARIES(temporalgraphv2_build_simplified ${LIBS})

ADD_EXECUTABLE(tger_build_simplified TGER_build_simplified.cc)
ADD_DEPENDENCIES(tger_build_simplified ${DEPS})
TARGET_LINK_LIBRARIES(tger_build_simplified ${LIBS})

ADD_EXECUTABLE(tger_query_parallel_simplified TGER_query_parallel_simplified.cc)
ADD_DEPENDENCIES(tger_query_parallel_simplified ${DEPS})
TARGET_LINK_LIBRARIES(tger_query_parallel_simplified ${LIBS})

ADD_EXECUTABLE(tger_query_parallel_simplified-varying_elemsperleaf TGER_query_parallel_simplified-varying_elemsperleaf.cc)
ADD_DEPENDENCIES(tger_query_parallel_simplified-varying_elemsperleaf ${DEPS})
TARGET_LINK_LIBRARIES(tger_query_parallel_simplified-varying_elemsperleaf ${LIBS})

ADD_EXECUTABLE(pararray_query_parallel_simplified ParArray_query_parallel_simplified.cc)
ADD_DEPENDENCIES(pararray_query_parallel_simplified ${DEPS})
TARGET_LINK_LIBRARIES(pararray_query_parallel_simplified ${LIBS})

ADD_EXECUTABLE(pst_bench_build PST_bench_build.cc)
ADD_DEPENDENCIES(pst_bench_build ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_build ${LIBS})

ADD_EXECUTABLE(tger_bench_build TGER_bench_build.cc)
ADD_DEPENDENCIES(tger_bench_build ${DEPS})
TARGET_LINK_LIBRARIES(tger_bench_build ${LIBS})

# "count results" performance as function of window size.
ADD_EXECUTABLE(pst_bench_count_results-percentiles PST_bench_count_results-percentiles.cc)
ADD_DEPENDENCIES(pst_bench_count_results-percentiles ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_count_results-percentiles ${LIBS})

# "count results" (version with prefix summed array) performance as function of window size.
ADD_EXECUTABLE(pst_bench_count_results_array-percentiles PST_bench_count_results_array-percentiles.cc)
ADD_DEPENDENCIES(pst_bench_count_results_array-percentiles ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_count_results_array-percentiles ${LIBS})

ADD_EXECUTABLE(pst_bench_query PST_bench_query.cc)
ADD_DEPENDENCIES(pst_bench_query ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query ${LIBS})

# Query performance as function of window size.
ADD_EXECUTABLE(pst_bench_query-percentiles PST_bench_query-percentiles.cc)
ADD_DEPENDENCIES(pst_bench_query-percentiles ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query-percentiles ${LIBS})

# Parallel = with parallel implementation for the query method.
ADD_EXECUTABLE(pst_bench_query_parallel PST_bench_query_parallel.cc)
ADD_DEPENDENCIES(pst_bench_query_parallel ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query_parallel ${LIBS})

# Query performance as function of window size.
ADD_EXECUTABLE(pst_bench_query_parallel-percentiles PST_bench_query_parallel-percentiles.cc)
ADD_DEPENDENCIES(pst_bench_query_parallel-percentiles ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query_parallel-percentiles ${LIBS})

# Parallel = with parallel implementation for the query method.
# using local arrays instead of parallel hash table
ADD_EXECUTABLE(pst_bench_query_parallel_local_arrays PST_bench_query_parallel_local_arrays.cc)
ADD_DEPENDENCIES(pst_bench_query_parallel_local_arrays ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query_parallel_local_arrays ${LIBS})

# Query performance as function of window size.
ADD_EXECUTABLE(pst_bench_query_parallel_local_arrays-percentiles PST_bench_query_parallel_local_arrays-percentiles.cc)
ADD_DEPENDENCIES(pst_bench_query_parallel_local_arrays-percentiles ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_query_parallel_local_arrays-percentiles ${LIBS})

# Multithreaded = with multiple client threads on the benchmark.
ADD_EXECUTABLE(pst_bench_multithreaded_query PST_bench_multithreaded_query.cc)
ADD_DEPENDENCIES(pst_bench_multithreaded_query ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_multithreaded_query ${LIBS})

# These two benchmarks yield the following warning  on the latest Tapir clang:
#
# "Tapir loop not transformed: failed to use divide-and-conquer loop spawning.
#  Compile with -Rpass-analysis=loop-spawning-ti for more details."
#
ADD_EXECUTABLE(pst_bench_cilkthreaded_query PST_bench_cilkthreaded_query.cc)
ADD_DEPENDENCIES(pst_bench_cilkthreaded_query ${DEPS})
TARGET_LINK_LIBRARIES(pst_bench_cilkthreaded_query ${LIBS})

ADD_EXECUTABLE(memleak_multithreaded_bench MemLeakMultithreaded_bench.cc)
ADD_DEPENDENCIES(memleak_multithreaded_bench ${DEPS})
TARGET_LINK_LIBRARIES(memleak_multithreaded_bench ${LIBS})
