#ifndef PBBS_COMMON_NDHASH_H_
#define PBBS_COMMON_NDHASH_H_

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "sequence.h"

/*
 * Compatibility replacement for the old PBBS ndHash Table interface.
 *
 * TGDB only uses:
 *
 *   Table<Hash, intT> table(expected_size, Hash(), 1);
 *   table.insert(value);
 *   table.entries();
 *   table.clear();
 *
 * The number of results is counted before insertion, and each result is
 * inserted once. Therefore, a concurrent append buffer is sufficient and
 * avoids the overhead of a general-purpose hash table.
 */
template <class HASH, class IndexT>
class Table {
 public:
  using eType = typename HASH::eType;

  // Kept public for compatibility with old debugging code that accesses m.
  IndexT m;

  Table(IndexT expected_size, HASH /*unused_hash*/, int /*unused*/)
      : m(expected_size),
        capacity_(ToSize(expected_size)),
        next_(0),
        data_(capacity_ == 0 ? nullptr : new eType[capacity_]) {}

  Table(const Table&) = delete;
  Table& operator=(const Table&) = delete;

  ~Table() { delete[] data_; }

  bool insert(eType value) {
    const std::size_t position =
        next_.fetch_add(1, std::memory_order_relaxed);

    if (position >= capacity_) {
      std::cerr
          << "ndHash compatibility table overflow: capacity="
          << capacity_ << ", attempted position=" << position << '\n';
      std::abort();
    }

    data_[position] = value;
    return true;
  }

  _seq<eType> entries() {
    const std::size_t count = next_.load(std::memory_order_acquire);

    if (count > capacity_) {
      std::cerr << "Invalid ndHash compatibility table size\n";
      std::abort();
    }

    return _seq<eType>(data_, static_cast<long>(count));
  }

  void clear() {
    next_.store(0, std::memory_order_release);
  }

  std::size_t size() const {
    return next_.load(std::memory_order_acquire);
  }

  std::size_t mem_size() const {
    return capacity_ * sizeof(eType);
  }

 private:
  static std::size_t ToSize(IndexT value) {
    if constexpr (std::numeric_limits<IndexT>::is_signed) {
      if (value < 0) {
        std::cerr << "Negative ndHash compatibility table capacity\n";
        std::abort();
      }
    }

    return static_cast<std::size_t>(value);
  }

  std::size_t capacity_;
  std::atomic<std::size_t> next_;
  eType* data_;
};

#endif  // PBBS_COMMON_NDHASH_H_