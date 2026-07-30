#include "core/Point2D.h"

#include "gtest/gtest.h"

namespace core {

TEST(Point2DTest, ItWorks) {
  Point2D<double, int> p(1.0, 2);
  EXPECT_EQ(p.X(), 1.0);
  EXPECT_EQ(p.Y(), 2);
  p.SetX(3.0);
  p.SetY(4);
  EXPECT_EQ(p.X(), 3.0);
  EXPECT_EQ(p.Y(), 4);
}

}  // namespace core

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
