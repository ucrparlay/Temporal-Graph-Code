#ifndef PREDICATE_H_
#define PREDICATE_H_

#include <functional>
#include <vector>

#include "temporal_edge.h"

enum class TimestampPredicateKind {
  kGreaterThan,
  kLessThan,
  kEqual,
  kGreaterThanOrEqual,
  kLessThanOrEqual,
  kBetween,
  kCustom
};

enum class IntervalPredicateKind {
  kLGreaterThan,
  kLLessThan,
  kRGreaterThan,
  kRLessThan,
  kCover,
  kCustom
};

template <typename TemporalInfo, typename Edge>
class TemporalPredicate;

template <typename Edge>
class TemporalPredicate<Timestamp, Edge> {
 public:
  using Kind = TimestampPredicateKind;

  static TemporalPredicate GreaterThan(Timestamp ts) {
    return TemporalPredicate(Kind::kGreaterThan, ts, 0, {});
  }
  static TemporalPredicate LessThan(Timestamp ts) {
    return TemporalPredicate(Kind::kLessThan, ts, 0, {});
  }
  static TemporalPredicate Equal(Timestamp ts) {
    return TemporalPredicate(Kind::kEqual, ts, 0, {});
  }
  static TemporalPredicate GreaterThanOrEqual(Timestamp ts) {
    return TemporalPredicate(Kind::kGreaterThanOrEqual, ts, 0, {});
  }
  static TemporalPredicate LessThanOrEqual(Timestamp ts) {
    return TemporalPredicate(Kind::kLessThanOrEqual, ts, 0, {});
  }
  static TemporalPredicate Between(Timestamp l, Timestamp r) {
    return TemporalPredicate(Kind::kBetween, l, r, {});
  }
  static TemporalPredicate Custom(std::function<bool(const Edge&)> fn) {
    return TemporalPredicate(Kind::kCustom, 0, 0, std::move(fn));
  }

  Kind kind() const { return kind_; }
  Timestamp lhs() const { return lhs_; }
  Timestamp rhs() const { return rhs_; }

  Timestamp lhs() const { return lhs_; }
  Timestamp rhs() const { return rhs_; }

  bool Evaluate(const Edge& e) const {
    const Timestamp ts = e.temporal_info;
    switch (kind_) {
      case Kind::kGreaterThan:
        return ts > lhs_;
      case Kind::kLessThan:
        return ts < lhs_;
      case Kind::kEqual:
        return ts == lhs_;
      case Kind::kGreaterThanOrEqual:
        return ts >= lhs_;
      case Kind::kLessThanOrEqual:
        return ts <= lhs_;
      case Kind::kBetween:
        return lhs_ <= ts && ts <= rhs_;
      case Kind::kCustom:
        return custom_ ? custom_(e) : true;
    }
    return false;
  }

 private:
  TemporalPredicate(Kind kind, Timestamp lhs, Timestamp rhs,
                    std::function<bool(const Edge&)> custom)
      : kind_(kind), lhs_(lhs), rhs_(rhs), custom_(std::move(custom)) {}

  Kind kind_;
  Timestamp lhs_;
  Timestamp rhs_;
  std::function<bool(const Edge&)> custom_;
};

template <typename Edge>
class TemporalPredicate<TimeInterval, Edge> {
 public:
  using Kind = IntervalPredicateKind;

  static TemporalPredicate L_gt(Timestamp ts) {
    return TemporalPredicate(Kind::kLGreaterThan, ts, {});
  }
  static TemporalPredicate L_lt(Timestamp ts) {
    return TemporalPredicate(Kind::kLLessThan, ts, {});
  }
  static TemporalPredicate R_gt(Timestamp ts) {
    return TemporalPredicate(Kind::kRGreaterThan, ts, {});
  }
  static TemporalPredicate R_lt(Timestamp ts) {
    return TemporalPredicate(Kind::kRLessThan, ts, {});
  }
  static TemporalPredicate Cover(Timestamp ts) {
    return TemporalPredicate(Kind::kCover, ts, {});
  }
  static TemporalPredicate Custom(std::function<bool(const Edge&)> fn) {
    return TemporalPredicate(Kind::kCustom, 0, std::move(fn));
  }

  Kind kind() const { return kind_; }
  Timestamp ts() const { return ts_; }

  bool Evaluate(const Edge& e) const {
    const Timestamp l = e.temporal_info.first;
    const Timestamp r = e.temporal_info.second;
    switch (kind_) {
      case Kind::kLGreaterThan:
        return l > ts_;
      case Kind::kLLessThan:
        return l < ts_;
      case Kind::kRGreaterThan:
        return r > ts_;
      case Kind::kRLessThan:
        return r < ts_;
      case Kind::kCover:
        return l <= ts_ && ts_ <= r;
      case Kind::kCustom:
        return custom_ ? custom_(e) : true;
    }
    return false;
  }

 private:
  TemporalPredicate(Kind kind, Timestamp ts, std::function<bool(const Edge&)> custom)
      : kind_(kind), ts_(ts), custom_(std::move(custom)) {}

  Kind kind_;
  Timestamp ts_;
  std::function<bool(const Edge&)> custom_;
};

template <typename Predicate, typename Edge>
bool MatchAllPredicates(const std::vector<Predicate>& predicates, const Edge& e) {
  for (const auto& pred : predicates) {
    if (!pred.Evaluate(e)) return false;
  }
  return true;
}

#endif  // PREDICATE_H_
