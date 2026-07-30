#ifndef CORE_INTERVAL_H_
#define CORE_INTERVAL_H_

#include "core/Point2D.h"
#include "core/Point3D.h"

#include <functional>
#include <sstream>
#include <type_traits>

namespace core {

// Intervals *with* payload are represented as 3D points where the first 2
// dimensions are integral type.
template <typename IntType, typename PayloadType = void>
class Interval {
  static_assert(std::is_integral<IntType>::value,
                "Interval dimension must be an integral type.");

 private:
  Point3D<IntType, IntType, PayloadType> point_;

 public:
  // Default ctor for containers.
  Interval() : point_() {}

  explicit Interval(const IntType& start, const IntType& end,
                    const PayloadType& payload)
      : point_(start, end, payload) {
    // TODO: runtime assert end >= start?
  }

  // Getters / Setters.
  // TODO: start and end instead of X and Y.
  const IntType& X() const { return point_.X(); }
  const IntType& Y() const { return point_.Y(); }
  const PayloadType& Z() const { return point_.Z(); }

  // Perf debugging.
  void PrintSize() const {
    std::cerr << "Interval size:" << std::endl;
    std::cerr << "start=" << sizeof(point_.X()) << std::endl;
    std::cerr << "end=" << sizeof(point_.Y()) << std::endl;
    std::cerr << "payload=" << sizeof(point_.Z()) << std::endl;
  }

  // Hash by the integral dimensions only.
  size_t Hash() const {
    /*
    std::stringstream ss;
    ss << point_;
    return std::hash<std::string>{}(ss.str());
    */
    size_t h1 = std::hash<IntType>{}(point_.X());
    size_t h2 = std::hash<IntType>{}(point_.Y());
    return h1 ^ (h2 << 1);
  }

  const std::string ToString() const {
    std::stringstream ss;
    ss << point_;
    return ss.str();
  }

  friend bool operator==(const Interval& lhs, const Interval& rhs) {
    return (lhs.point_ == rhs.point_);
  }
  friend bool operator!=(const Interval& lhs, const Interval& rhs) {
    return !(lhs == rhs);
  }
  friend bool operator<(const Interval& lhs, const Interval& rhs) {
    return std::tie(lhs.X(), lhs.Y(), lhs.Z()) <
           std::tie(rhs.X(), rhs.Y(), rhs.Z());
  }

  friend std::ostream& operator<<(std::ostream& os,
                                  const Interval<IntType, PayloadType>& i) {
    os << i.point_;
    return os;
  }

  friend std::istream& operator>>(std::istream& is,
                                  Interval<IntType, PayloadType>& i) {
    is >> i.point_;
    return is;
  }
};

// Intervals without payload are represented as 2D points where each dimension
// is an integral type.
template <typename IntType>
class Interval<IntType, void> {
 private:
  Point2D<IntType, IntType> point_;

 public:
  // Ctors.
  Interval() : point_() {}
  explicit Interval(const IntType& start, const IntType& end)
      : point_(start, end) {
    // TODO: runtime assert end >= start?
  }

  // Getters / Setters
  const IntType& X() const { return point_.X(); }
  const IntType& Y() const { return point_.Y(); }
  void Z() const {}

  // Perf debugging.
  void PrintSize() const {
    std::cerr << "Interval size:" << std::endl;
    std::cerr << "start=" << sizeof(point_.X()) << std::endl;
    std::cerr << "end=" << sizeof(point_.Y()) << std::endl;
  }

  // Hash by the integral dimensions only.
  size_t Hash() const {
    /*
    std::stringstream ss;
    ss << point_;
    return std::hash<std::string>{}(ss.str());
    */
    size_t h1 = std::hash<IntType>{}(point_.X());
    size_t h2 = std::hash<IntType>{}(point_.Y());
    return h1 ^ (h2 << 1);
  }

  const std::string ToString() const {
    std::stringstream ss;
    ss << point_;
    return ss.str();
  }

  friend bool operator==(const Interval& lhs, const Interval& rhs) {
    return (lhs.point_ == rhs.point_);
  }
  friend bool operator!=(const Interval& lhs, const Interval& rhs) {
    return !(lhs == rhs);
  }
  friend bool operator<(const Interval& lhs, const Interval& rhs) {
    return std::tie(lhs.X(), lhs.Y()) < std::tie(rhs.X(), rhs.Y());
  }

  friend std::ostream& operator<<(std::ostream& os,
                                  const Interval<IntType, void>& i) {
    os << i.point_;
    return os;
  }

  friend std::istream& operator>>(std::istream& is,
                                  Interval<IntType, void>& i) {
    is >> i.point_;
    return is;
  }
};

// Alias commonly used interval types.
using UI64Interval = Interval<uint64_t, void>;
using UI32Interval = Interval<uint32_t, void>;
using TimeInterval = Interval<time_t, void>;
using TimeIntervalUI64Data = Interval<time_t, uint64_t>;

}  // namespace core

#endif  // CORE_INTERVAL_H_
