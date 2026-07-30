#ifndef CORE_POINT2D_H_
#define CORE_POINT2D_H_

#include <iostream>
#include <type_traits>

namespace core {

/**
 * A 2-dimensional point. Each dimension may have a different type.
 */
template <typename XT, typename YT>
class alignas(16) Point2D {
  // FIXME: static assert fails when interval is value on map?
  /*
    // Only allow primitive types as dimensions.
    static_assert(std::is_fundamental<XT>::value,
                  "Provided dimension is invalid");
    static_assert(std::is_fundamental<YT>::value,
                  "Provided dimension is invalid");
  */
 private:
  // Coordinates.
  XT x_;
  YT y_;

 public:
  // Need default ctor for STXXL b-tree container.
  Point2D() : x_(0), y_(0) {}

  Point2D(const XT& x, const YT& y) : x_(x), y_(y) {}

  // Getters / setters.
  const XT& X() const { return x_; }
  const YT& Y() const { return y_; }
  void SetX(const XT& x) { x_ = x; }
  void SetY(const YT& y) { y_ = y; }

  friend bool operator==(const Point2D& lhs, const Point2D& rhs) {
    return (lhs.x_ == rhs.x_ && lhs.y_ == rhs.y_);
  }
  friend bool operator!=(const Point2D& lhs, const Point2D& rhs) {
    return !(lhs == rhs);
  }

  friend std::ostream& operator<<(std::ostream& os, const Point2D<XT, YT>& p) {
    return (os << p.x_ << " " << p.y_);
  }

  friend std::istream& operator>>(std::istream& is, Point2D<XT, YT>& p) {
    return (is >> p.x_ >> p.y_);
  }
};

}  // namespace core

#endif  // CORE_POINT2D_H_
