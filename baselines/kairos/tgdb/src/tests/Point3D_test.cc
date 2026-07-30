#include "core/Point3D.h"

#include "gtest/gtest.h"

namespace core {

TEST(Point3DTest, ItWorks) {
  Point3D<double, int, double> p(1.0, 2, 5.0);
  EXPECT_EQ(p.X(), 1.0);
  EXPECT_EQ(p.Y(), 2);
  EXPECT_EQ(p.Z(), 5.0);
  p.SetX(3.0);
  p.SetY(4);
  p.SetZ(2.0);
  EXPECT_EQ(p.X(), 3.0);
  EXPECT_EQ(p.Y(), 4);
  EXPECT_EQ(p.Z(), 2.0);
}

}  // namespace core

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
