#pragma once

#include <cstdint>
#include <stdexcept>
#include <utility>

#include <parlay/primitives.h>
#include <parlay/sequence.h>
#include "utils/temporal_bfs_profile.h"

#include "types.h"

class TemporalVertexSubset {
 public:
  TemporalVertexSubset()
      : n_(0),
        m_(0),
        sparse_valid_(true),
        dense_valid_(false),
        is_dense_(false) {}

  explicit TemporalVertexSubset(uintV n)
      : n_(n),
        m_(0),
        sparse_valid_(true),
        dense_valid_(false),
        is_dense_(false) {}

  TemporalVertexSubset(uintV n, uintV single_vertex)
      : n_(n),
        m_(1),
        sparse_(1, single_vertex),
        sparse_valid_(true),
        dense_valid_(false),
        is_dense_(false) {}

  TemporalVertexSubset(
      uintV n,
      parlay::sequence<uintV>&& sparse)
      : n_(n),
        m_(sparse.size()),
        sparse_(std::move(sparse)),
        sparse_valid_(true),
        dense_valid_(false),
        is_dense_(false) {}

  // Dense frontier. Count m safely using size_t.
  static TemporalVertexSubset FromDense(
      uintV n,
      parlay::sequence<uint8_t>&& dense) {
        auto t0= Clock::now();

    TemporalVertexSubset out;

    out.n_ = n;
    out.dense_ = std::move(dense);

    auto counts = parlay::delayed_tabulate(
        out.dense_.size(),
        [&](size_t i) -> size_t {
          return out.dense_[i] != 0 ? 1 : 0;
        });

    out.m_ = parlay::reduce(counts);

    out.sparse_valid_ = false;
    out.dense_valid_ = true;
    out.is_dense_ = true;
    auto t1= Clock::now();
    TemporalBFSProfile::from_dense_time += SecondsSince(t0, t1);
    ++TemporalBFSProfile::from_dense_calls;

    return out;
  }

  // Optional fast constructor when caller already knows m.
  static TemporalVertexSubset FromDense(
      uintV n,
      size_t m,
      parlay::sequence<uint8_t>&& dense) {

    TemporalVertexSubset out;

    out.n_ = n;
    out.m_ = m;
    out.dense_ = std::move(dense);

    out.sparse_valid_ = false;
    out.dense_valid_ = true;
    out.is_dense_ = true;

    return out;
  }

  uintV numRows() const {
    return n_;
  }

  // O(1)
  size_t numNonzeros() const {
    return m_;
  }

  // O(1)
  size_t size() const {
    return m_;
  }

  // O(1)
  bool isEmpty() const {
    return m_ == 0;
  }

  bool dense() const {
    return is_dense_;
  }

  void toDense() {
    if (!dense_valid_) {
      auto t0= Clock::now();
      dense_ = parlay::sequence<uint8_t>(
          static_cast<size_t>(n_),
          0);

      parlay::parallel_for(
          0,
          sparse_.size(),
          [&](size_t i) {
            dense_[sparse_[i]] = 1;
          });

      dense_valid_ = true;
      auto t1= Clock::now();
      TemporalBFSProfile::to_dense_time += SecondsSince(t0, t1);
      ++TemporalBFSProfile::to_dense_calls;
    }

    is_dense_ = true;
  }

  void toSparse() {
    if (!sparse_valid_) {
      auto t0 = Clock::now();
      auto packed = parlay::pack_index(dense_);

      sparse_ = parlay::map(
          packed,
          [](size_t v) -> uintV {
            return static_cast<uintV>(v);
          });

      // Sanity check: cached cardinality must match bitmap.
      if (sparse_.size() != m_) {
        throw std::runtime_error(
            "TemporalVertexSubset: inconsistent frontier cardinality");
      }

      sparse_valid_ = true;
      auto t1 = Clock::now();
      TemporalBFSProfile::to_sparse_time += SecondsSince(t0, t1);
      ++TemporalBFSProfile::to_sparse_calls;
    }

    is_dense_ = false;
  }

  uintV vtx(size_t i) const {
    return sparse_[i];
  }

  bool isIn(uintV v) const {
    return dense_[v] != 0;
  }

  const parlay::sequence<uintV>& sparse() const {
    return sparse_;
  }

 private:
  uintV n_;
  size_t m_;

  parlay::sequence<uintV> sparse_;
  parlay::sequence<uint8_t> dense_;

  bool sparse_valid_;
  bool dense_valid_;
  bool is_dense_;
};