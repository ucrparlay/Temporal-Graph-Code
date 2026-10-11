CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

FILE(GLOB CORE_TEST_FILES "*_test.cc" )

SET(DEPS
  # internal deps
  core
  generators
  stats

  # 3rd party projects.
  cilkrts-project
  googletest-project
)

SET(LIBS
  # internal libs
  core
  stats

  # system libs
  pthread

  # 3rd party static libs.
  ${CILKRTS_LIB}
  ${GTEST_LIB}
  ${GTEST_MAIN_LIB}
)

ADD_EXECUTABLE(point2d_test Point2D_test.cc)
ADD_DEPENDENCIES(point2d_test ${DEPS})
TARGET_LINK_LIBRARIES(point2d_test ${LIBS})
ADD_TEST(point2d_test point2d_test)

ADD_EXECUTABLE(point3d_test Point3D_test.cc)
ADD_DEPENDENCIES(point3d_test ${DEPS})
TARGET_LINK_LIBRARIES(point3d_test ${LIBS})
ADD_TEST(point3d_test point3d_test)

ADD_EXECUTABLE(pst_test PST_test.cc)
ADD_DEPENDENCIES(pst_test ${DEPS})
TARGET_LINK_LIBRARIES(pst_test ${LIBS})
ADD_TEST(pst_test pst_test)

ADD_EXECUTABLE(tger_test TGER_test.cc)
ADD_DEPENDENCIES(tger_test ${DEPS})
TARGET_LINK_LIBRARIES(tger_test ${LIBS})
ADD_TEST(tger_test tger_test)

ADD_EXECUTABLE(pst_debug_test PST_debug_test.cc)
ADD_DEPENDENCIES(pst_debug_test ${DEPS})
TARGET_LINK_LIBRARIES(pst_debug_test ${LIBS})
ADD_TEST(pst_debug_test pst_debug_test)

ADD_EXECUTABLE(pst_print_test PST_print_test.cc)
ADD_DEPENDENCIES(pst_print_test ${DEPS})
TARGET_LINK_LIBRARIES(pst_print_test ${LIBS})
ADD_TEST(pst_print_test pst_print_test)

#ADD_EXECUTABLE(temporaledgestream_test TemporalEdgeStream_test.cc)
#ADD_DEPENDENCIES(temporaledgestream_test ${DEPS})
#TARGET_LINK_LIBRARIES(temporaledgestream_test ${LIBS})
#ADD_TEST(temporaledgestream_test temporaledgestream_test)

ADD_EXECUTABLE(orderingpredicates_test OrderingPredicates_test.cc)
ADD_DEPENDENCIES(orderingpredicates_test ${DEPS})
TARGET_LINK_LIBRARIES(orderingpredicates_test ${LIBS})
ADD_TEST(orderingpredicates_test orderingpredicates_test)

ADD_EXECUTABLE(densityhistogram2d_test DensityHistogram2D_test.cc)
ADD_DEPENDENCIES(densityhistogram2d_test ${DEPS})
TARGET_LINK_LIBRARIES(densityhistogram2d_test ${LIBS})
ADD_TEST(densityhistogram2d_test densityhistogram2d_test)
