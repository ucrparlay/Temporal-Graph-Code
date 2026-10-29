CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

SET(DEPS
  core
  generators
  temporal_ligra

  # 3rd party projects.
  ${CILKRTS_PROJECT}
  ${STXLL_PROJECT}
)
SET(LIBS
  core
  generators
  temporal_ligra
  pthread

  # 3rd party static libs.
  ${CILKRTS_LIB}
  ${STXXL_LIB}
)

ADD_EXECUTABLE(temporaledges TemporalEdgeStreamGenerator_main.cc)
ADD_DEPENDENCIES(temporaledges ${DEPS})
TARGET_LINK_LIBRARIES(temporaledges ${LIBS})

# Temporal Ligra-based apps: temporal paths. These are parallel versions of algos in:
# https://www.vldb.org/pvldb/vol7/p721-wu.pdf
#
# "Hybrid" strategy: uses cost model to decide when to index subset of vertices using PST, as well as when to use the PST index.
ADD_EXECUTABLE(temporalpath-earliestarrival-hybrid TemporalPath-EarliestArrival-Hybrid_main.cc)  # AKA "foremost"
ADD_DEPENDENCIES(temporalpath-earliestarrival-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-earliestarrival-hybrid ${LIBS})
# Copy of above, but trying out different ordering predicates
ADD_EXECUTABLE(temporalpath-earliestarrival-succeeds-hybrid TemporalPath-EarliestArrival-Succeeds-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalpath-earliestarrival-succeeds-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-earliestarrival-succeeds-hybrid ${LIBS})
ADD_EXECUTABLE(temporalpath-latestdeparture-hybrid TemporalPath-LatestDeparture-Hybrid_main.cc)  # AKA "reverse-foremost"
ADD_DEPENDENCIES(temporalpath-latestdeparture-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-latestdeparture-hybrid ${LIBS})
ADD_EXECUTABLE(temporalpath-fastest-hybrid TemporalPath-Fastest-Hybrid_main.cc)  # Path with smallest elapsed time
ADD_DEPENDENCIES(temporalpath-fastest-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-fastest-hybrid ${LIBS})
ADD_EXECUTABLE(temporalpath-shortest-hybrid TemporalPath-Shortest-Hybrid_main.cc)  # Path of shortest distance (total edge weight)
ADD_DEPENDENCIES(temporalpath-shortest-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-shortest-hybrid ${LIBS})
# Same as temporal paths above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalpath-earliestarrival-regularedgemap TemporalPath-EarliestArrival-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalpath-earliestarrival-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-earliestarrival-regularedgemap ${LIBS})
ADD_EXECUTABLE(temporalpath-latestdeparture-regularedgemap TemporalPath-LatestDeparture-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalpath-latestdeparture-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-latestdeparture-regularedgemap ${LIBS})
ADD_EXECUTABLE(temporalpath-fastest-regularedgemap TemporalPath-Fastest-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalpath-fastest-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-fastest-regularedgemap ${LIBS})
ADD_EXECUTABLE(temporalpath-shortest-regularedgemap TemporalPath-Shortest-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalpath-shortest-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalpath-shortest-regularedgemap ${LIBS})

# Temporal Ligra-based apps: Betweeness Centrality using Fastest paths count.
ADD_EXECUTABLE(temporalbc-fastest-hybrid TemporalBC-Fastest-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalbc-fastest-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalbc-fastest-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalbc-fastest-regularedgemap TemporalBC-Fastest-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalbc-fastest-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalbc-fastest-regularedgemap ${LIBS})

# Temporal Ligra-based apps: Betweeness Centrality using Shortest paths count.
ADD_EXECUTABLE(temporalbc-shortest-hybrid TemporalBC-Shortest-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalbc-shortest-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalbc-shortest-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalbc-shortest-regularedgemap TemporalBC-Shortest-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalbc-shortest-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalbc-shortest-regularedgemap ${LIBS})

# Temporal Ligra-based apps: K-Core.
ADD_EXECUTABLE(temporalkcore-hybrid TemporalKCore-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalkcore-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalkcore-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalkcore-regularedgemap TemporalKCore-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalkcore-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalkcore-regularedgemap ${LIBS})

ADD_EXECUTABLE(kcore_cover kcore_cover.cc)
ADD_DEPENDENCIES(kcore_cover ${DEPS})
TARGET_LINK_LIBRARIES(kcore_cover ${LIBS})

# Temporal Ligra-based apps: K-Core (bucketing version).
#ADD_EXECUTABLE(temporalkcorebucketing-hybrid TemporalKCoreBucketing-Hybrid_main.cc)
#ADD_DEPENDENCIES(temporalkcorebucketing-hybrid ${DEPS})
#TARGET_LINK_LIBRARIES(temporalkcorebucketing-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalkcorebucketing-regularedgemap TemporalKCoreBucketing-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalkcorebucketing-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalkcorebucketing-regularedgemap ${LIBS})

# Temporal Ligra-based apps: PageRank.
ADD_EXECUTABLE(temporalpagerank-hybrid TemporalPageRank-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalpagerank-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalpagerank-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalpagerank-regularedgemap TemporalPageRank-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalpagerank-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalpagerank-regularedgemap ${LIBS})

# Temporal Ligra-based apps: BFS.
ADD_EXECUTABLE(temporalbfs-hybrid TemporalBFS-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalbfs-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalbfs-hybrid ${LIBS})

ADD_EXECUTABLE(bfs_cover bfs_cover.cc)
ADD_DEPENDENCIES(bfs_cover ${DEPS})
TARGET_LINK_LIBRARIES(bfs_cover ${LIBS})

# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalbfs-regularedgemap TemporalBFS-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalbfs-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalbfs-regularedgemap ${LIBS})

# Temporal Ligra-base apps; Connected Components.
ADD_EXECUTABLE(temporalcomponents-hybrid TemporalComponents-Hybrid_main.cc)
ADD_DEPENDENCIES(temporalcomponents-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporalcomponents-hybrid ${LIBS})
# Same as above, but using Ligra's regular edgeMap.
ADD_EXECUTABLE(temporalcomponents-regularedgemap TemporalComponents-RegularEdgeMap_main.cc)
ADD_DEPENDENCIES(temporalcomponents-regularedgemap ${DEPS})
TARGET_LINK_LIBRARIES(temporalcomponents-regularedgemap ${LIBS})

ADD_EXECUTABLE(cc_cover cc_cover.cc)
ADD_DEPENDENCIES(cc_cover ${DEPS})
TARGET_LINK_LIBRARIES(cc_cover ${LIBS})

ADD_EXECUTABLE(index_size index_size.cc)
ADD_DEPENDENCIES(index_size ${DEPS})
TARGET_LINK_LIBRARIES(index_size ${LIBS})

# XXX: Testing this out for ordering predicates: triangle count.
ADD_EXECUTABLE(temporaltriangle-hybrid TemporalTriangle-Hybrid_main.cc)
ADD_DEPENDENCIES(temporaltriangle-hybrid ${DEPS})
TARGET_LINK_LIBRARIES(temporaltriangle-hybrid ${LIBS})


# Ligra-based apps: MST in temporal graphs.
# http://www.cs.cuhk.hk/~adafu/Pub/MST-sigmod2015.pdf
#ADD_EXECUTABLE(temporal-mst TemporalMST_main.cc)
#ADD_DEPENDENCIES(temporal-mst ${DEPS})
#TARGET_LINK_LIBRARIES(temporal-mst ${LIBS})

# XXX: this is not a temporal graph app per se, but we're cheating with the
# prefix here so that we can reuse all those experiment scripts to process
# the results from this...
ADD_EXECUTABLE(temporal-cardinalityestimatoraccuracy CardinalityEstimatorAccuracy.cc)
ADD_DEPENDENCIES(temporal-cardinalityestimatoraccuracy ${DEPS})
TARGET_LINK_LIBRARIES(temporal-cardinalityestimatoraccuracy ${LIBS})

ADD_EXECUTABLE(printtemporalgraphstats PrintTemporalGraphStats_main.cc)
ADD_DEPENDENCIES(printtemporalgraphstats ${DEPS})
TARGET_LINK_LIBRARIES(printtemporalgraphstats ${LIBS})

# Scratch space.
ADD_EXECUTABLE(boost_flat_map boost_flat_map.cc)
ADD_DEPENDENCIES(boost_flat_map ${DEPS})
TARGET_LINK_LIBRARIES(boost_flat_map ${LIBS})

ADD_EXECUTABLE(test_pmem_alloc test_pmem_alloc.cc)
ADD_DEPENDENCIES(test_pmem_alloc ${DEPS})
TARGET_LINK_LIBRARIES(test_pmem_alloc ${LIBS})

ADD_EXECUTABLE(pmem_alignment pmem_alignment.cc)
ADD_DEPENDENCIES(pmem_alignment ${DEPS})
TARGET_LINK_LIBRARIES(pmem_alignment ${LIBS})

ADD_EXECUTABLE(pmem_and_dax_kmem_kind pmem_and_dax_kmem_kind.c)
ADD_DEPENDENCIES(pmem_and_dax_kmem_kind ${DEPS})
TARGET_LINK_LIBRARIES(pmem_and_dax_kmem_kind ${LIBS})

ADD_EXECUTABLE(pmem_config pmem_config.c)
ADD_DEPENDENCIES(pmem_config ${DEPS})
TARGET_LINK_LIBRARIES(pmem_config ${LIBS})

ADD_EXECUTABLE(pmem_cpp_allocator pmem_cpp_allocator.cc)
ADD_DEPENDENCIES(pmem_cpp_allocator ${DEPS})
TARGET_LINK_LIBRARIES(pmem_cpp_allocator ${LIBS})

ADD_EXECUTABLE(pmem_usable_size pmem_usable_size.c)
ADD_DEPENDENCIES(pmem_usable_size ${DEPS})
TARGET_LINK_LIBRARIES(pmem_usable_size ${LIBS})

ADD_EXECUTABLE(density_test density_test.cc)
ADD_DEPENDENCIES(density_test ${DEPS})
TARGET_LINK_LIBRARIES(density_test ${LIBS})

ADD_EXECUTABLE(hist_test hist_test.cc)
ADD_DEPENDENCIES(hist_test ${DEPS})
TARGET_LINK_LIBRARIES(hist_test ${LIBS})

ADD_EXECUTABLE(pbbs_reduce pbbs_reduce.cc)
ADD_DEPENDENCIES(pbbs_reduce ${DEPS})
TARGET_LINK_LIBRARIES(pbbs_reduce ${LIBS})

ADD_EXECUTABLE(pbbs_reduce2 pbbs_reduce2.cc)
ADD_DEPENDENCIES(pbbs_reduce2 ${DEPS})
TARGET_LINK_LIBRARIES(pbbs_reduce2 ${LIBS})

ADD_EXECUTABLE(vec_vs_array vec_vs_array.cc)
ADD_DEPENDENCIES(vec_vs_array ${DEPS})
TARGET_LINK_LIBRARIES(vec_vs_array ${LIBS})

#ADD_EXECUTABLE(ligra_reduce ligra_reduce.cc)
#ADD_DEPENDENCIES(ligra_reduce ${DEPS})
#TARGET_LINK_LIBRARIES(ligra_reduce ${LIBS})

# using boost/histogram
ADD_EXECUTABLE(hist2d_test hist2d_test.cc)
ADD_DEPENDENCIES(hist2d_test ${DEPS})
TARGET_LINK_LIBRARIES(hist2d_test ${LIBS})

# tuple expansion using variadic template. playing with this so that i can
# rewrite Interva.h as a vanilla std::tuple.
ADD_EXECUTABLE(tuple_test tuple_test.cc)
ADD_DEPENDENCIES(tuple_test ${DEPS})
TARGET_LINK_LIBRARIES(tuple_test ${LIBS})



ADD_EXECUTABLE(cover cover.cc)
ADD_DEPENDENCIES(cover ${DEPS})
TARGET_LINK_LIBRARIES(cover ${LIBS})
