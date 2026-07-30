#include <iostream>
#include <vector>

#include "core/Interval.h"
#include "core/PST.h"

#include "pbbs/common/sequence.h"

struct notNeg {
  bool operator()(int A) { return A >= 0; }
};

int main() {
  using namespace core;

  // Joana: May 25, I have forgotten what I was trying to do verify here >.<
  //
  // From reading the sourc ecode, it looks like a scheme in which each worker
  // deliberately carves its own reserved space for intermediate results. It
  // seems fairly wasteful storage-wise, to be honest, but maybe it does allow
  // for better parallelism AND for me to remove that silly vector copy from the
  // PST api?  Need to measure here the time it takes for each of these guys
  // though, as I'm not sure right now what sort of baseline I was trying to
  // compare against here.

  std::vector<UI64Interval> intervals;
  size_t n = 10000;
  for (size_t i = 0; i < n; ++i) {
    intervals.push_back(UI64Interval(i, i + 10));
  }

  PST<UI64Interval> idx(intervals);
  size_t max_x = n / 2;
  size_t min_y = 0;
  size_t max_y = n / 2;
  size_t count = idx.CountResults(max_x, min_y, max_y);

  // per-worker: stores the last idx
  int* last_entry = newA(int, __cilkrts_get_nworkers());
  cilk_for(size_t i = 0; i < __cilkrts_get_nworkers(); i++) {
    last_entry[i] = 0;
  }

  // per-worker: stores the actual results
  size_t m = count * __cilkrts_get_nworkers();
  int* results = newA(int, m);
  cilk_for(size_t i = 0; i < m; i++) { results[i] = -1; }

  cilk_for(size_t i = 0; i < n; i++) {
    if (intervals[i].X() <= max_x && intervals[i].Y() >= min_y &&
        intervals[i].Y() <= max_y) {
      size_t offset = __cilkrts_get_worker_number() * count;
      size_t n_found = last_entry[__cilkrts_get_worker_number()];
      results[offset + n_found] = __cilkrts_get_worker_number();
      last_entry[__cilkrts_get_worker_number()]++;
    }
  }

  /* // debugging how balanced worker assignments are
  for (size_t i = 0; i < __cilkrts_get_nworkers(); i++) {
    std::cerr << "last_entry[" << i << "] = " << last_entry[i] << std::endl;
  }
  */

  // TODO: do the last step of ligra::sequence::filter out the notNeg()
  // and return just that single vector instead.

  size_t non_neg = 0;
  for (size_t i = 0; i < m; i++) {
    if (results[i] >= 0) {
      non_neg++;
    }
  }

  size_t sum_counts = 0;
  for (size_t i = 0; i < __cilkrts_get_nworkers(); i++) {
    sum_counts += last_entry[i];
  }

  std::cerr << "THESE SHOULD ALL MATCH: count = " << count
            << ", non_neg = " << non_neg << ", sum_counts = " << sum_counts
            << std::endl;

  return 0;
}
