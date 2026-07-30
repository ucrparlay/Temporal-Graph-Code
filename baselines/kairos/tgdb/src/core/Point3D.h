#ifndef CORE_POINT3D_H_
#define CORE_POINT3D_H_

#include "core/Point2D.h"

#include <iostream>
#include <type_traits>

namespace core {

/**
 * A 3-dimensional point. Each dimension may have a different type.
 */
template <typename XT, typename YT, typename ZT>
class alignas(32) Point3D {
  // FIXME: put this back once Point2D static asserts work on map<x, Interval>
  /*
    // First 2 dimensions checked in Point2D.
    static_assert(std::is_fundamental<ZT>::value,
                  "Provided dimension is invalid");
  */
 private:
  // Coordinates: a 2-d point, plus a Z coordinate.
  Point2D<XT, YT> point_2d_;
  ZT z_;

 public:
  // Need default ctor for STXXL b-tree container.
  Point3D() : point_2d_(), z_() {}

  explicit Point3D(const XT& x, const YT& y, const ZT& z)
      : point_2d_(x, y), z_(z) {}

  // Getters / setters.
  const XT& X() const { return point_2d_.X(); }
  const YT& Y() const { return point_2d_.Y(); }
  const ZT& Z() const { return z_; }
  void SetX(const XT& x) { point_2d_.SetX(x); }
  void SetY(const YT& y) { point_2d_.SetY(y); }
  void SetZ(const ZT& z) { z_ = z; }

  friend bool operator==(const Point3D& lhs, const Point3D& rhs) {
    return (lhs.point_2d_ == rhs.point_2d_ && lhs.z_ == rhs.z_);
  }
  friend bool operator!=(const Point3D& lhs, const Point3D& rhs) {
    return !(lhs == rhs);
  }

  friend std::ostream& operator<<(std::ostream& os,
                                  const Point3D<XT, YT, ZT>& p) {
    os << p.point_2d_ << " " << p.z_;
    return os;
  }

  friend std::istream& operator>>(std::istream& is, Point3D<XT, YT, ZT>& p) {
    return (is >> p.point_2d_ >> p.z_);
  }
};

}  // namespace core

#endif  // CORE_POINT3D_H_
