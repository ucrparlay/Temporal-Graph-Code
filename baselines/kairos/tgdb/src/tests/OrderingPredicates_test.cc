#include "core/OrderingPredicates.h"
#include "core/TemporalEdge.h"

#include "gtest/gtest.h"

namespace core {

TEST(OrderingPredicatesTest, ItWorks) {
  //    0 1 2 3 4 5 6 7 8 9 10 11 12
  // A:       [   ]
  // B:                 [    ]
  // C:     [   ]
  // D:   [               ]
  // E:               [         ]
  // F: [                          ]
  // G: [   ]
  // H:                     [      ]
  TemporalEdge A(Edge(0, 0), 3, 5);
  TemporalEdge B(Edge(0, 0), 8, 10);
  TemporalEdge C(Edge(0, 0), 2, 4);
  TemporalEdge D(Edge(0, 0), 1, 9);
  TemporalEdge E(Edge(0, 0), 7, 11);
  TemporalEdge F(Edge(0, 0), 0, 12);
  TemporalEdge G(Edge(0, 0), 0, 2);
  TemporalEdge H(Edge(0, 0), 10, 12);

  EXPECT_EQ(true, ordering_predicates::EdgePrecedes()(A, B));
  EXPECT_EQ(true, ordering_predicates::EdgeStrictlyPrecedes()(A, B));
  EXPECT_EQ(true, ordering_predicates::EdgeSucceeds()(B, A));
  EXPECT_EQ(true, ordering_predicates::EdgeStrictlySucceeds()(B, A));
  EXPECT_EQ(true, ordering_predicates::EdgeContains()(D, C));
  EXPECT_EQ(true, ordering_predicates::EdgeOverlaps()(D, E));
  EXPECT_EQ(true, ordering_predicates::EdgeSucceeds()(E, C));
  EXPECT_EQ(true, ordering_predicates::EdgeStrictlySucceeds()(E, C));
  EXPECT_EQ(true, ordering_predicates::EdgeStrictlyContains()(F, A));
  EXPECT_EQ(true, ordering_predicates::EdgeStrictlyContains()(F, D));
  EXPECT_EQ(true, ordering_predicates::EdgeContains()(F, D));
  EXPECT_EQ(true, ordering_predicates::EdgeContains()(F, G));
  EXPECT_EQ(false, ordering_predicates::EdgeStrictlyContains()(F, G));
  EXPECT_EQ(true, ordering_predicates::EdgeFinishedBy()(F, H));
  EXPECT_EQ(false, ordering_predicates::EdgeFinishedBy()(H, F));
  EXPECT_EQ(false, ordering_predicates::EdgeFinishedBy()(G, F));

  // Same as above, but with uintE.
  uintE A_start = A.StartTime();
  uintE A_end = A.EndTime();
  uintE B_start = B.StartTime();
  uintE B_end = B.EndTime();
  uintE C_start = C.StartTime();
  uintE C_end = C.EndTime();
  uintE D_start = D.StartTime();
  uintE D_end = D.EndTime();
  uintE E_start = E.StartTime();
  uintE E_end = E.EndTime();
  uintE F_start = F.StartTime();
  uintE F_end = F.EndTime();
  uintE G_start = G.StartTime();
  uintE G_end = G.EndTime();
  uintE H_start = H.StartTime();
  uintE H_end = H.EndTime();

  EXPECT_EQ(true, ordering_predicates::Precedes<uintE>()(A_start, A_end,
                                                         B_start, B_end));
  EXPECT_EQ(true, ordering_predicates::StrictlyPrecedes<uintE>()(
                      A_start, A_end, B_start, B_end));
  EXPECT_EQ(true, ordering_predicates::Succeeds<uintE>()(B_start, B_end,
                                                         A_start, A_end));
  EXPECT_EQ(true, ordering_predicates::StrictlySucceeds<uintE>()(
                      B_start, B_end, A_start, A_end));
  EXPECT_EQ(true, ordering_predicates::Contains<uintE>()(D_start, D_end,
                                                         C_start, C_end));
  EXPECT_EQ(true, ordering_predicates::Overlaps<uintE>()(D_start, D_end,
                                                         E_start, E_end));
  EXPECT_EQ(true, ordering_predicates::Succeeds<uintE>()(E_start, E_end,
                                                         C_start, C_end));
  EXPECT_EQ(true, ordering_predicates::StrictlySucceeds<uintE>()(
                      E_start, E_end, C_start, C_end));
  EXPECT_EQ(true, ordering_predicates::StrictlyContains<uintE>()(
                      F_start, F_end, A_start, A_end));
  EXPECT_EQ(true, ordering_predicates::StrictlyContains<uintE>()(
                      F_start, F_end, D_start, D_end));
  EXPECT_EQ(true, ordering_predicates::Contains<uintE>()(F_start, F_end,
                                                         D_start, D_end));
  EXPECT_EQ(true, ordering_predicates::Contains<uintE>()(F_start, F_end,
                                                         G_start, G_end));
  EXPECT_EQ(false, ordering_predicates::StrictlyContains<uintE>()(
                       F_start, F_end, G_start, G_end));
  EXPECT_EQ(true, ordering_predicates::FinishedBy<uintE>()(F_start, F_end,
                                                           H_start, H_end));
  EXPECT_EQ(false, ordering_predicates::FinishedBy<uintE>()(H_start, H_end,
                                                            F_start, F_end));
  EXPECT_EQ(false, ordering_predicates::FinishedBy<uintE>()(G_start, G_end,
                                                            F_start, F_end));
}

}  // namespace core

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
