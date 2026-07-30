#ifndef CORE_TEMPORAL_GRAPH__H_
#define CORE_TEMPORAL_GRAPH__H_

#include "core/Interval.h"
#include "core/PMEMAlloc.h"
#include "core/PST.h"
#include "core/TemporalEdge.h"
#include "core/TuningConstants.h"
#include "core/Vertex.h"
#include "stats/DensityHistogram.h"
#include "stats/DensityHistogram2D.h"

#include <boost/histogram.hpp>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <scoped_allocator>
#include <tuple>
#include <vector>
#include "math.h"

#include "cilk/cilk.h"
#include "glog/logging.h"
#include "ligra/graph.h"
#include "ligra/vertex.h"

// NOTE: Use ligra/sequence.h and ligra/utils.h for sequence:: instead of
// pbbs/common/lib/sequence_ops.h
//#include "ligra/sequence.h"
//#include "ligra/utils.h"

#include <memkind.h>

namespace bh = boost::histogram;

namespace core {

// Used for calculating cardinality estimator accuracy.
struct notNeg {
  bool operator()(int A) { return A >= 0; }
};
// Used for calculating cardinality estimator accuracy.
struct intLT {
  bool operator()(uintT a, uintT b) { return a < b; };
};

class TemporalGraph {
  using IntType = time_t;
  using TimeIntervalVertexIdData = Interval<IntType, VertexId>;

  // Using default allocator for DRAM.
  using PSTType = PST<TimeIntervalVertexIdData>;
  using PSTEdges = std::map<const VertexId, std::unique_ptr<PSTType>>;

  // Histogram for cardinality estimation.
  using Histogram2D = bh::histogram<
      std::tuple<bh::axis::regular<double, boost::use_default,
                                   boost::use_default, boost::use_default>,
                 bh::axis::regular<double, boost::use_default,
                                   boost::use_default, boost::use_default>>,
      bh::unlimited_storage<std::allocator<char>>>;
  using PerVertexHist2d =
      std::map<const VertexId, std::unique_ptr<Histogram2D>>;
  using PerVertexHist =
      std::map<const VertexId,
               std::unique_ptr<stats::DensityHistogram<IntType>>>;
  using PerVertexDensityHist2D =
      std::map<const VertexId,
               std::unique_ptr<stats::DensityHistogram2D<IntType>>>;

 private:
  // vertex -> collection of incoming temporal edges
  PSTEdges in_edges_;

  // vertex -> collection of outgoing temporal edges
  PSTEdges out_edges_;

  // Number of vertices.
  size_t num_vertices_;

  // Number of edges.
  size_t num_edges_;

  // Min vertex degree cutoff for building a PST index for a given vertex.
  size_t min_degree_cutoff_;

  // Whether to use adaptive selectivity when deciding between linear scan over
  // CSR or query the vertex PST index.
  bool use_adaptive_;

  // Query selectivity threshold used for deciding whether to use a PST index
  // for a given vertex. Unit is fraction of total, e.g., "0.05" is a max
  // selectivity of 5%.  Only used if "use_adaptive_" is set to false.
  double max_selectivity_;

  // The handle for allocating read-only data structures on PMEM, e.g., PSTs.
  std::optional<PMEMAlloc> pmem_alloc_;

  /*
    // Global histogram for cardinality estimation.
    Histogram2D hist2d_;
  */

  // Per-vertex 2D histogram for cardinality estimation.
  PerVertexDensityHist2D in_hist2d_;
  PerVertexDensityHist2D out_hist2d_;

  // Per-worker metrics:
  // - number of vertices indexed
  // - number of indexes accessed
  // - number of all accesses (regardless of CSR vs index)
  // - number of times an idx was eligible
  // - number of estimator false negatives (should use index, but did not)
  // - number of estimator false positives (should NOT use index, but did)
  // - number of estimator true positives (should use index and did)
  // - number of estimator true negatives (should not use index and did not)
  size_t* n_indexed_;
  size_t* n_idx_accessed_;
  size_t* n_all_access_;
  size_t* n_idx_eligible_;
  size_t* n_card_false_neg_;
  size_t* n_card_false_pos_;
  size_t* n_card_true_pos_;
  size_t* n_card_true_neg_;

  // No default ctor.
  TemporalGraph() {}

  /**
   * Next set of functor objects are used for determining boundaries of
   * per-vertex histograms:
   *
   * 1. Min start time.
   * 2. Max start time.
   * 3. Min duration.
   * 4. Max duration.
   */
  struct minST {
    TimeIntervalVertexIdData operator()(const TimeIntervalVertexIdData& a,
                                        const TimeIntervalVertexIdData& b) {
      return (a.X() < b.X()) ? a : b;
    }
  };
  struct maxST {
    TimeIntervalVertexIdData operator()(const TimeIntervalVertexIdData& a,
                                        const TimeIntervalVertexIdData& b) {
      return (a.X() > b.X()) ? a : b;
    }
  };
  struct minDur {
    TimeIntervalVertexIdData operator()(const TimeIntervalVertexIdData& a,
                                        const TimeIntervalVertexIdData& b) {
      IntType d1 = a.Y() - a.X();
      IntType d2 = b.Y() - b.X();

      return (d1 < d2) ? a : b;
    }
  };
  struct maxDur {
    TimeIntervalVertexIdData operator()(const TimeIntervalVertexIdData& a,
                                        const TimeIntervalVertexIdData& b) {
      IntType d1 = a.Y() - a.X();
      IntType d2 = b.Y() - b.X();

      return (d1 > d2) ? a : b;
    }
  };

  // Heuristic for calculating number of bins per histogram dimension:
  //
  // 1. Cap number of bins for a single dimension at a 100.
  // 2. Ideally we want at least 20 items per bin. We don't know the underlying
  // distribution, however.
  //
  // XXX: Update -> we're now using fixed 100 x 100 2D histograms.
  size_t NumberOfBins(size_t item_count) const {
    /*
    size_t items_per_bin = 20;
    size_t max_num_bins = 100;

    if (item_count < items_per_bin) {
      return 1;
    }

    size_t bin_size = (item_count / items_per_bin);

    return std::min(bin_size, max_num_bins);
  */
    return 100;
  }

  template <typename LigraVertex>
  void Build(const graph<LigraVertex>& G) {
    // Per-worker metrics:
    // - number of vertices indexed
    // - number of indexes accessed
    size_t n_workers = __cilkrts_get_nworkers();

    // Index all vertices in G that have degree larger or equal to min cutoff.
    // All other remaining vertices are accessed from CSR graph.
    //
    // We don't remove indexed vertices from CSR graph, as we may still resort
    // to the CSR when cardinality estimates deem index too expensive to query
    // (e.g., query selectivity is too low).
    cilk_for(size_t i = 0; i < G.n; i++) {
      LigraVertex u = G.V[i];

      // Outgoing edges.
      auto d = u.getOutDegree();
      if (d >= min_degree_cutoff_) {
        n_indexed_[__cilkrts_get_worker_number()] += 1;

        TimeIntervalVertexIdData* out = newA(TimeIntervalVertexIdData, d);

        cilk_for(size_t j = 0; j < d; j++) {
          // FIXME(jmftrindade): we're ignoring weight here! Should use a
          // std::pair instead for storing <outngh, outwght>
          TimeIntervalVertexIdData interval(
              u.getOutStartTime(j), u.getOutEndTime(j), u.getOutNeighbor(j));
          out[j] = interval;
        }

        // TODO(jmftrindade): this is the part where I can migrate to use the
        // new PSTTuple class.
        std::vector<TimeIntervalVertexIdData> out_intervals(out, out + d);
        out_edges_[i] = std::make_unique<PSTType>(out_intervals, pmem_alloc_);

        // TODO: reduce copy pasta
        // Histogram boundaries for X axis: [min start time, max start time]
        auto min_st_int = pbbs::sequence::reduce(out, d, minST());
        IntType min_st = min_st_int.X();
        auto max_st_int = pbbs::sequence::reduce(out, d, maxST());
        IntType max_st = max_st_int.X() + 1;  // open-ended

        // Histogram boundaries for Y axis: [min duration, max duration).
        auto min_dur_int = pbbs::sequence::reduce(out, d, minDur());
        auto min_dur = min_dur_int.Y() - min_dur_int.X();
        auto max_dur_int = pbbs::sequence::reduce(out, d, maxDur());
        auto max_dur = (max_dur_int.Y() - max_dur_int.X()) + 1;  // open-ended
        auto n_bins = NumberOfBins(d);

        out_hist2d_[i] = std::make_unique<stats::DensityHistogram2D<IntType>>(
            n_bins, min_st, max_st, min_dur, max_dur);
        auto& h = *out_hist2d_[i];
        // FIXME: put cilk_for back once I figure out why jemalloc deallocate
        // issue for large datasets if parallel inserts to histogram.
        // https://github.com/jemalloc/jemalloc/issues/1860
        // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
        for (size_t j = 0; j < d; j++) {
          const auto& interval = out[j];
          h.AddItem(interval.X(), interval.Y() - interval.X());
        }
        h.DoneFilling();
        // hist size is 312 bytes in both versions below
        // std::cerr << "h.SizeInBytes()=" << h.SizeInBytes() << std::endl;
        // std::cerr << "sizeof(h)=" << sizeof(h) << std::endl;

        free(out);
      }

      // Incoming edges.
      d = u.getInDegree();
      if (d >= min_degree_cutoff_) {
        TimeIntervalVertexIdData* in = newA(TimeIntervalVertexIdData, d);

        cilk_for(size_t j = 0; j < d; j++) {
          // FIXME: we're ignoring weight here! Should use a std::pair instead
          // for storing <outngh, outwght>
          TimeIntervalVertexIdData interval(
              u.getInStartTime(j), u.getInEndTime(j), u.getInNeighbor(j));
          in[j] = interval;
        }

        std::vector<TimeIntervalVertexIdData> in_intervals(in, in + d);
        in_edges_[i] = std::make_unique<PSTType>(in_intervals, pmem_alloc_);

        // TODO: reduce copy pasta
        // Histogram boundaries for X axis: [min start time, max start time]
        auto min_st_int = pbbs::sequence::reduce(in, d, minST());
        IntType min_st = min_st_int.X();
        auto max_st_int = pbbs::sequence::reduce(in, d, maxST());
        IntType max_st = max_st_int.X() + 1;  // open-ended

        // Histogram boundaries for Y axis: [min duration, max duration).
        auto min_dur_int = pbbs::sequence::reduce(in, d, minDur());
        auto min_dur = min_dur_int.Y() - min_dur_int.X();
        auto max_dur_int = pbbs::sequence::reduce(in, d, maxDur());
        auto max_dur = (max_dur_int.Y() - max_dur_int.X()) + 1;  // open-ended
        auto n_bins = NumberOfBins(d);

        in_hist2d_[i] = std::make_unique<stats::DensityHistogram2D<IntType>>(
            n_bins, min_st, max_st, min_dur, max_dur);
        auto& h = *in_hist2d_[i];
        // FIXME: put cilk_for back once I figure out why jemalloc deallocate
        // issue for large datasets if parallel inserts to histogram.
        // https://github.com/jemalloc/jemalloc/issues/1860
        // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
        for (size_t j = 0; j < d; j++) {
          const auto& interval = in[j];
          h.AddItem(interval.X(), interval.Y() - interval.X());
        }
        h.DoneFilling();

        free(in);
      }
    }  // cilk_for all vertices...
  }

 public:
  template <typename LigraVertex>
  explicit TemporalGraph(const graph<LigraVertex>& csr_graph,
                         bool should_use_pmem = false,
                         size_t min_degree_cutoff = 8192 /* heuristic */,
                         double max_selectivity = 0.01 /* heuristic */)
      : in_edges_(),
        out_edges_(),
        num_vertices_(csr_graph.n),
        num_edges_(csr_graph.m),
        min_degree_cutoff_(min_degree_cutoff),  // heuristic
        use_adaptive_(false),                   // XXX: better name
        max_selectivity_(max_selectivity),
        pmem_alloc_(PMEMAlloc()),
        in_hist2d_(),
        out_hist2d_(),
        n_indexed_(nullptr),
        n_idx_accessed_(nullptr),
        n_all_access_(nullptr),
        n_idx_eligible_(nullptr),
        n_card_false_neg_(nullptr),
        n_card_false_pos_(nullptr),
        n_card_true_neg_(nullptr),
        n_card_true_pos_(nullptr) {
    // Initialize PST hashmap entries so that can update elements in
    // parallel later on. Unfortunately, this step needs to be done
    // sequentially. See:
    // https://stackoverflow.com/questions/31131743/is-stdvector-thread-safe-and-concurrent-by-default-why-or-why-not
    //
    // TODO: Use pbbs parallel hash map instead (usage example in PST.h).
    for (VertexId i = 0; i < csr_graph.n; i++) {
      in_edges_[i] = nullptr;
      out_edges_[i] = nullptr;

      // Per-vertex cardinality estimation.
      in_hist2d_[i] = nullptr;
      out_hist2d_[i] = nullptr;
    }

    if (should_use_pmem) {
      bool success = pmem_alloc_->Init();

      if (!success) {
        std::cerr << "WARNING: could not initialize PMEM" << std::endl;
        pmem_alloc_.reset();
      } else {
        std::cerr << "Successfully initialized PMEM." << std::endl;
      }
    } else {
      pmem_alloc_.reset();
    }

    // Initialize per-worker metrics.
    size_t n_workers = __cilkrts_get_nworkers();
    n_indexed_ = newA(size_t, n_workers);
    n_idx_accessed_ = newA(size_t, n_workers);
    n_all_access_ = newA(size_t, n_workers);
    n_idx_eligible_ = newA(size_t, n_workers);
    n_card_false_neg_ = newA(size_t, n_workers);
    n_card_false_pos_ = newA(size_t, n_workers);
    n_card_true_neg_ = newA(size_t, n_workers);
    n_card_true_pos_ = newA(size_t, n_workers);
    for (size_t i = 0; i < n_workers; i++) {
      n_indexed_[i] = 0;
      n_idx_accessed_[i] = 0;
      n_all_access_[i] = 0;
      n_idx_eligible_[i] = 0;
      n_card_false_neg_[i] = 0;
      n_card_false_pos_[i] = 0;
      n_card_true_neg_[i] = 0;
      n_card_true_pos_[i] = 0;
    }

    Build(csr_graph);
  }

  // Print metrics on destruction.
  ~TemporalGraph() {
    size_t n_workers = __cilkrts_get_nworkers();
    size_t n_indexed = pbbs::sequence::plusReduce(n_indexed_, n_workers);
    size_t n_idx_accessed =
        pbbs::sequence::plusReduce(n_idx_accessed_, n_workers);
    size_t n_all_access = pbbs::sequence::plusReduce(n_all_access_, n_workers);
    size_t n_idx_eligible =
        pbbs::sequence::plusReduce(n_idx_eligible_, n_workers);
    size_t n_card_false_neg =
        pbbs::sequence::plusReduce(n_card_false_neg_, n_workers);
    size_t n_card_false_pos =
        pbbs::sequence::plusReduce(n_card_false_pos_, n_workers);
    size_t n_card_true_neg =
        pbbs::sequence::plusReduce(n_card_true_neg_, n_workers);
    size_t n_card_true_pos =
        pbbs::sequence::plusReduce(n_card_true_pos_, n_workers);

    std::cerr << "n_indexed=" << n_indexed << std::endl;
    std::cerr << "n_idx_accessed=" << n_idx_accessed << std::endl;
    std::cerr << "n_all_access=" << n_all_access << std::endl;
    std::cerr << "n_idx_eligible=" << n_idx_eligible << std::endl;
    std::cerr << "n_card_false_neg=" << n_card_false_neg << std::endl;
    std::cerr << "n_card_false_pos=" << n_card_false_pos << std::endl;
    std::cerr << "n_card_true_neg=" << n_card_true_neg << std::endl;
    std::cerr << "n_card_true_pos=" << n_card_true_pos << std::endl;
  }

  // Getters / setters.
  size_t NumVertices() const { return num_vertices_; }
  size_t NumEdges() const { return num_edges_; }

  size_t MinDegreeCutoff() const {
    // Per-worker metrics entry.
    n_all_access_[__cilkrts_get_worker_number()] += 1;

    return min_degree_cutoff_;
  }

  // Retrieves source_id's outgoing edges that are within temporal query
  // interval.
  //
  // XXX: This should only be called for vertices that have been indexed by a
  // PST.  Do this by checking that its degree is higher than MinDegreeCutoff().
  std::vector<TimeIntervalVertexIdData> QueryOutgoingEdges(
      VertexId source_id, IntType max_x, IntType min_y, IntType max_y) const {
    std::vector<TimeIntervalVertexIdData> results;

    auto it = out_edges_.find(source_id);
    if (it == out_edges_.end() || it->second == nullptr) {
      return results;
    }

    return (it->second)->QueryParallelLocalArrays(max_x, min_y, max_y);
  }

  // Retrieves source_id's incoming edges that are within temporal query
  // interval.
  //
  // XXX: This should only be called for vertices that have been indexed by a
  // PST.  Do this by checking that its degree is higher than MinDegreeCutoff().
  std::vector<TimeIntervalVertexIdData> QueryIncomingEdges(
      VertexId dest_id, IntType max_x, IntType min_y, IntType max_y) const {
    std::vector<TimeIntervalVertexIdData> results;

    auto it = in_edges_.find(dest_id);
    if (it == in_edges_.end() || it->second == nullptr) {
      return results;
    }

    return (it->second)->QueryParallelLocalArrays(max_x, min_y, max_y);
  }

  // Decides whether to use PST index based on estimated selectivity of temporal
  // query.  If the number of edges satisfying the query is estimated to be
  // *low* (i.e., query is *highly* selective), then using the PST index should
  // be advantageous.  Otherwise, we should default to using a linear scan over
  // the CSR graph.
  bool ShouldUseOutIndex(VertexId source_id, IntType start_time,
                         IntType end_time) const {
    // Per-worker metrics entry.
    n_idx_eligible_[__cilkrts_get_worker_number()] += 1;

    auto it = out_hist2d_.find(source_id);

    // Shouldn't really happen: callers should check first if vertex is indexed
    // in the first place.
    if (it == out_hist2d_.end() || it->second == nullptr) {
      return false;
    }

    // x is start time: [start_time, end_time], or [start_time, end_time+1)
    IntType x_start = start_time;
    IntType x_end = end_time + 1;

    // y is duration, and goes from 0 (min_duration) to query duration (end_time
    // - start_time). In other words: [0, duration + 1)
    IntType y_start = 0;
    IntType y_end = (end_time - start_time) + 1;

    // It is only worthwhile to use the index if a low enough number of edges
    // satisfies the query.
    //
    // Specifically, we want to keep in mind the asymptotic complexity of the
    // PST-based index, which is O(lg n + k), where k is the number of results
    // in the query and n is the number of entries in the index. Hence, as k
    // gets closer to n, the query runtime behaves closer to O(n) than to O(lg
    // n).
    //
    // At first, we thought it sufficed to use an "adaptive" threshold of
    // sqrt(n) as the upper bound for the number of results, since sqrt(n) is
    // always strictly smaller than n. That turned out to be too small of a
    // threshold, so we went with a function still strictly smaller than n, but
    // not *that* small: n / log(n).
    const auto& h = (it->second);
    auto selectivity = h->GetDensityAndCounts(x_start, x_end, y_start, y_end);
    /*
        std::optional<double> selectivity =
            h->GetDensity(x_start, x_end, y_start, y_end);
    */
    if (!selectivity.has_value()) {
      return false;
    }

    // tuple format: <density, query_bin_count, total_count>
    double density = std::get<0>(*selectivity);
    double max_selectivity = max_selectivity_;

    // use adaptive selectivity if enabled
    if (use_adaptive_) {
      // auto k = std::get<1>(*selectivity);  // unused
      auto n = std::get<2>(*selectivity);

      // See note above about "adaptive" threshold.
      double nom = double(n) / log(n);
      double denom = double(n);
      double max_selectivity = nom / denom;
    }

    // TODO: use epsilon for comparison.
    bool should_use_index = (density <= max_selectivity);

    if (should_use_index) {
      n_idx_accessed_[__cilkrts_get_worker_number()] += 1;
    }

    return should_use_index;
  }

  // Decides whether to use PST index based on estimated selectivity of temporal
  // query.  If the number of edges satisfying the query is estimated to be
  // *low* (i.e., query is *highly* selective), then using the PST index should
  // be advantageous.  Otherwise, we should default to using a linear scan over
  // the CSR graph.
  //
  // FIXME: make sure this is kept in sync with the ShouldUseOutIndex implemen-
  // tation above, which is the correct version.
  bool ShouldUseInIndex(VertexId dest_id, IntType start_time,
                        IntType end_time) const {
    // Per-worker metrics entry.
    n_idx_eligible_[__cilkrts_get_worker_number()] += 1;

    auto it = in_hist2d_.find(dest_id);

    // Shouldn't really happen: callers should check first if vertex is indexed
    // in the first place.
    if (it == in_hist2d_.end() || it->second == nullptr) {
      std::cerr << "FIXME: vertex " << dest_id << " has no incoming edges!"
                << std::endl;
      return false;
    }

    // x is start time: [start_time, end_time], or [start_time, end_time+1)
    IntType x_start = start_time;
    IntType x_end = end_time + 1;

    // y is duration, and goes from 0 (min_duration) to query duration (end_time
    // - start_time). In other words: [0, duration + 1)
    IntType y_start = 0;
    IntType y_end = (end_time - start_time) + 1;

    // It is only worthwhile to use the index if a low enough number of edges
    // satisfies the query.
    //
    // Specifically, we want to keep in mind the asymptotic complexity of the
    // PST-based index, which is O(lg n + k), where k is the number of results
    // in the query and n is the number of entries in the index. Hence, as k
    // gets closer to n, the query runtime behaves closer to O(n) than to O(lg
    // n).
    //
    // At first, we thought it sufficed to use an "adaptive" threshold of
    // sqrt(n) as the upper bound for the number of results, since sqrt(n) is
    // always strictly smaller than n. That turned out to be too small of a
    // threshold, so we went with a function still strictly smaller than n, but
    // not *that* small: n / log(n).
    const auto& h = (it->second);
    auto selectivity = h->GetDensityAndCounts(x_start, x_end, y_start, y_end);
    /*
        std::optional<double> selectivity =
            h->GetDensity(x_start, x_end, y_start, y_end);
    */
    if (!selectivity.has_value()) {
      return false;
    }

    // tuple format: <density, query_bin_count, total_count>
    double density = std::get<0>(*selectivity);
    auto k = std::get<1>(*selectivity);
    auto n = std::get<2>(*selectivity);

    // See note above about "adaptive" threshold.
    double nom = double(n) / log(n);
    double denom = double(n);
    double max_selectivity = nom / denom;

    // TODO: use epsilon for comparison.
    bool should_use_index = (density <= max_selectivity);

    if (should_use_index) {
      n_idx_accessed_[__cilkrts_get_worker_number()] += 1;
    }

    return should_use_index;
  }

  // Given:
  //  - query window
  //
  // Returns:
  //  - summary stats for cardinality estimator accuracy as a
  //  tuple<
  //    error50th,      // 50th %ile relative error
  //    error95th,      // 95th %ile relative error
  //    error99th,      // 99th %ile relative error
  //    abs_error50th,  // 50th %ile absolute error
  //    abs_error95th,  // 95th %ile absolute error
  //    abs_error99th   // 99th %ile absolute error
  //  >
  //
  // XXX: This is here only for experiments on cardinality estimator accuracy.
  std::tuple<int, int, int, int, int, int>
  CalculateOutCardinalityEstimatorAccuracy(IntType start_time,
                                           IntType end_time) {
    int* errors = newA(int, num_vertices_);
    int* abs_errors = newA(int, num_vertices_);

    cilk_for(size_t i = 0; i < num_vertices_; i++) {
      errors[i] = -1;
      abs_errors[i] = -1;
    }

    cilk_for(size_t source_id = 0; source_id < num_vertices_; source_id++) {
      // Get estimate using hist2d.
      auto it_h = out_hist2d_.find(source_id);

      // Not every vertex has outgoing edges, which implies it may not have a
      // histogram built for it.
      if (it_h == out_hist2d_.end() || it_h->second == nullptr) {
        continue;
      }

      // x is start time: [start_time, end_time], or [start_time, end_time+1)
      IntType x_start = start_time;
      IntType x_end = end_time + 1;

      // y is duration, and goes from 0 (min_duration) to query duration
      // (end_time
      // - start_time). In other words: [0, duration + 1)
      IntType y_start = 0;
      IntType y_end = (end_time - start_time) + 1;

      const auto& h = (it_h->second);
      auto selectivity = h->GetDensityAndCounts(x_start, x_end, y_start, y_end);

      // XXX: This could also happen when there are no matches for the input
      // query. Should we then check the actual cardinality to see if it's 0?
      if (!selectivity.has_value()) {
        continue;
      }

      // tuple format: <density, query_bin_count, total_count>
      auto estimated = std::get<1>(*selectivity);
      auto total_count = std::get<2>(*selectivity);

      // Not every vertex has outgoing edges.
      auto it_v = out_edges_.find(source_id);
      if (it_v == out_edges_.end() || it_v->second == nullptr) {
        continue;
      }

      auto actual =
          (it_v->second)
              ->CountResults(end_time /* max_x */, start_time /* min_y*/,
                             end_time + 1 /* max_y*/);

      // error as percentage diff between estimated and actual density
      double est_density = double(estimated) / double(total_count);
      double act_density = double(actual) / double(total_count);
      // absolute error
      double diff = std::fabs(est_density - act_density);
      int int_abs_e = static_cast<int>(round(diff * 100.0));
      // relative error
      double e = (diff / act_density) * 100.0;
      int int_e = static_cast<int>(round(e));
      /*
            if (estimated != actual && estimated != 0) {
              std::cerr << "estimated=" << estimated << ", actual=" << actual
                        << ", est_density=" << est_density
                        << ", act_density=" << act_density << ", diff=" << diff
                        << ", error=" << e << ", int_e=" << int_e
                        << ", int_abs_e=" << int_abs_e << std::endl;
            }
      */
      errors[source_id] = int_e;
      abs_errors[source_id] = int_abs_e;

      // Keep track of confusion matrix metrics.
      // XXX: This needs to be refactored to avoid copy-pasta from
      // ShouldUseOutIndex.
      bool should_use_index_est = (est_density <= max_selectivity_);
      bool should_use_index_act = (act_density <= max_selectivity_);
      if (should_use_index_act) {
        if (should_use_index_est) {
          // should use index and did
          n_card_true_pos_[__cilkrts_get_worker_number()] += 1;
        } else {
          // should use index, but did not
          n_card_false_neg_[__cilkrts_get_worker_number()] += 1;
        }
      } else if (should_use_index_est) {
        // should not use index, but did
        n_card_false_pos_[__cilkrts_get_worker_number()] += 1;
      } else {
        // should not use index and did not
        n_card_true_neg_[__cilkrts_get_worker_number()] += 1;
      }
    }

    int* errors2 = newA(int, num_vertices_);
    auto nn_e =
        ligra::sequence::filter(errors, errors2, num_vertices_, notNeg());
    int* abs_errors2 = newA(int, num_vertices_);
    auto nn_abs_e = ligra::sequence::filter(abs_errors, abs_errors2,
                                            num_vertices_, notNeg());

    // calculate median, 95th and 99th percentiles
    sampleSort(errors2, nn_e, intLT());
    sampleSort(abs_errors2, nn_abs_e, intLT());
    size_t pct50 = nn_e / 2;
    size_t pct95 = static_cast<size_t>(round((nn_e * 95.0) / 100.0));
    size_t pct99 = static_cast<size_t>(round((nn_e * 99.0) / 100.0));
    std::tuple<int, int, int, int, int, int> stats = std::make_tuple(
        errors2[pct50], errors2[pct95], errors2[pct99], abs_errors2[pct50],
        abs_errors2[pct95], abs_errors2[pct99]);

    free(errors);
    free(errors2);
    free(abs_errors);
    free(abs_errors2);

    return stats;
  }

};  // namespace core

}  // namespace core

#endif  // CORE_TEMPORAL_GRAPH__H_
