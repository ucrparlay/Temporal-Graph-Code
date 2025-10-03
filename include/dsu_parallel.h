#ifndef DSU_PARALLEL_H_
#define DSU_PARALLEL_H_

#include <functional>

#include "parlay/primitives.h"
#include "parlay/sequence.h"
#include "union_find_rules.h"

template <typename T = size_t>
struct ParallelDSU {
  static std::function<T(T, parlay::sequence<T>&)> find;
  static std::function<T(T, T, parlay::sequence<T>&)> splice;
  static gbbs::unite_variants::UniteRemCAS<decltype(splice), decltype(find),
                                           find_atomic_halve, T,
                                           parlay::sequence<T>>
      unite;

  T n;
  ParallelDSU() : n(0) {}
  ParallelDSU(T n_) { Init(n_); }
  void Init(T n_) {
    n = n_;
    pa.assign(parlay::iota(n));
  }
  T Find(T x) { return find(x, pa); }
  void Unite(T x, T y) { unite(x, y, pa); }

 private:
  parlay::sequence<T> pa;
};

template <typename T>
std::function<T(T, parlay::sequence<T>&)> ParallelDSU<T>::find =
    gbbs::find_variants::find_compress<T, parlay::sequence<T>>;

template <typename T>
std::function<T(T, T, parlay::sequence<T>&)> ParallelDSU<T>::splice =
    gbbs::splice_variants::split_atomic_one<T, parlay::sequence<T>>;

template <typename T>
gbbs::unite_variants::UniteRemCAS<decltype(ParallelDSU<T>::splice),
                                  decltype(ParallelDSU<T>::find),
                                  find_atomic_halve, T, parlay::sequence<T>>
    ParallelDSU<T>::unite(ParallelDSU<T>::find, ParallelDSU<T>::splice);

#endif  // DSU_PARALLEL_H_
