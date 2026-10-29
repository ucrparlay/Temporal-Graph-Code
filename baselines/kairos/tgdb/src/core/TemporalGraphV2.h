#ifndef CORE_TEMPORAL_GRAPH_V2_H_
#define CORE_TEMPORAL_GRAPH_V2_H_

#include "core/Interval.h"
#include "core/LigraTypes.h"
#include "core/OrderingPredicates.h"
#include "core/PMEMAlloc.h"
#include "core/TGER.h"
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
#include <variant>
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

class TemporalGraphV2 {
  // Using default allocator for DRAM.
  using TEdgeSlice = core::WghTemporalEdgeTupleSlice;
  using TGERType = TGER<1 /* Heap */, 2 /* BST */, TEdgeSlice>;
  using FlippedTGERType = TGER<2 /* Heap */, 1 /* BST */, TEdgeSlice>;
  using TGEREdges = std::map<const VertexId, std::unique_ptr<TGERType>>;

  // Map storing regular or "flipped" TGER: currently unused.
  using TGERVariant =
      std::variant<std::unique_ptr<TGERType>, std::unique_ptr<FlippedTGERType>>;
  using TGERVariantEdges = std::map<const VertexId, TGERVariant>;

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
               std::unique_ptr<stats::DensityHistogram<Timestamp>>>;
  using PerVertexDensityHist2D =
      std::map<const VertexId,
               std::unique_ptr<stats::DensityHistogram2D<Timestamp>>>;

 private:
  // vertex -> collection of incoming temporal edges
  TGEREdges in_edges_;

  // vertex -> collection of outgoing temporal edges
  TGEREdges out_edges_;

  // Number of vertices.
  uintT num_vertices_;

  // Number of edges.
  uintT num_edges_;

  // Ordering predicate used for "stitching" temporal paths together.
  ordering_predicates::PathStitchingOp ordering_predicate_;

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
  uintT* n_indexed_;
  uintT* n_idx_accessed_;
  uintT* n_all_access_;
  uintT* n_idx_eligible_;
  uintT* n_card_false_neg_;
  uintT* n_card_false_pos_;
  uintT* n_card_true_pos_;
  uintT* n_card_true_neg_;

  // No default ctor.
  TemporalGraphV2() {}

  // Heuristic for calculating number of bins per histogram dimension:
  //
  // 1. Cap number of bins for a single dimension at a 100.
  // 2. Ideally we want at least 20 items per bin. We don't know the underlying
  // distribution, however.
  //
  // XXX: Update -> we're now using fixed 100 x 100 2D histograms.
  size_t NumberOfBins(uintT item_count) const {
    /*
    size_t items_per_bin = 20;
    size_t max_num_bins = 100;

    if (item_count < items_per_bin) {
      return 1;
    }

    uintT bin_size = (item_count / items_per_bin);

    return std::min(bin_size, max_num_bins);
  */
    return 100;
  }

  template <typename LigraVertex>
  void Build(const graph<LigraVertex>& G) {
    // Based on the predicate choice, we need to change the PST type
    // (e.g., max or min heap, flipped vs regular).
    HeapType heap_type = selectHeapType(ordering_predicate_);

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
    cilk_for(uintT i = 0; i < G.n; i++) {
      //      // Keeping track of number of vertices indexed so far.
      //      if (i % 10000 == 0) {
      //        std::cerr << "Processed " << i << " vertices so far..." <<
      //        std::endl;
      //      }

      LigraVertex u = G.V[i];

      // Outgoing edges.
      auto d = u.getOutDegree();
      if (d >= min_degree_cutoff_) {
        n_indexed_[__cilkrts_get_worker_number()] += 1;

        TEdgeSlice* out = newA(TEdgeSlice, d);

        cilk_for(uintT j = 0; j < d; j++) {
          out[j] = TEdgeSlice{u.getOutNeighbor(j), u.getOutStartTime(j),
                              u.getOutEndTime(j), u.getOutWeight(j)};

          //          if (j % 100000 == 0) {
          //            std::cerr << time(NULL) << ": Vertex " << i
          //                      << ", out edges converted = " << j <<
          //                      std::endl;
          //          }
        }

        out_edges_[i] =
            std::make_unique<TGERType>(out, d, heap_type, pmem_alloc_);

        // TODO: reduce copy pasta
        // Histogram boundaries for X axis: [min start time, max start time]
        auto min_st_int = ::sequence::reduce(out, d, minST());
        Timestamp min_st = std::get<TEDGESLICE_START_TIME>(min_st_int);
        auto max_st_int = ::sequence::reduce(out, d, maxST());
        Timestamp max_st =
            std::get<TEDGESLICE_START_TIME>(max_st_int) + 1;  // open-ended

        // TODO: should I go back to using start time here instead?
        // Histogram boundaries for Y axis: [min duration, max duration).
        auto min_dur_int = ::sequence::reduce(out, d, minDur());
        auto min_dur = std::get<TEDGESLICE_END_TIME>(min_dur_int) -
                       std::get<TEDGESLICE_START_TIME>(min_dur_int);
        auto max_dur_int = ::sequence::reduce(out, d, maxDur());
        auto max_dur = (std::get<TEDGESLICE_END_TIME>(max_dur_int) -
                        std::get<TEDGESLICE_START_TIME>(max_dur_int)) +
                       1;  // open-ended
        auto n_bins = NumberOfBins(d);

        out_hist2d_[i] = std::make_unique<stats::DensityHistogram2D<Timestamp>>(
            n_bins, min_st, max_st, min_dur, max_dur);
        auto& h = *out_hist2d_[i];
        // FIXME: put cilk_for back once I figure out why jemalloc deallocate
        // issue for large datasets if parallel inserts to histogram.
        // https://github.com/jemalloc/jemalloc/issues/1860
        // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
        for (uintT j = 0; j < d; j++) {
          const auto& t_edge = out[j];
          h.AddItem(std::get<TEDGESLICE_START_TIME>(t_edge),
                    std::get<TEDGESLICE_END_TIME>(t_edge) -
                        std::get<TEDGESLICE_START_TIME>(t_edge));
        }
        h.DoneFilling();
        // hist size is 312 bytes in both versions below
        // std::cerr << "h.SizeInBytes()=" << h.SizeInBytes() << std::endl;
        // std::cerr << "sizeof(h)=" << sizeof(h) << std::endl;

        free(out);  // FIXME: is it ok to free though? It is used by TGER...
      }

      // Incoming edges.
      d = u.getInDegree();
      if (d >= min_degree_cutoff_) {
        TEdgeSlice* in = newA(TEdgeSlice, d);

        cilk_for(uintT j = 0; j < d; j++) {
          in[j] = TEdgeSlice{u.getInNeighbor(j), u.getInStartTime(j),
                             u.getInEndTime(j), u.getInWeight(j)};
        }

        in_edges_[i] =
            std::make_unique<TGERType>(in, d, heap_type, pmem_alloc_);

        // TODO: reduce copy pasta
        // Histogram boundaries for X axis: [min start time, max start time]
        auto min_st_int = ::sequence::reduce(in, d, minST());
        Timestamp min_st = std::get<TEDGESLICE_START_TIME>(min_st_int);
        auto max_st_int = ::sequence::reduce(in, d, maxST());
        Timestamp max_st =
            std::get<TEDGESLICE_START_TIME>(max_st_int) + 1;  // open-ended

        // TODO: should I go back to using start time here instead?
        // Histogram boundaries for Y axis: [min duration, max duration).
        auto min_dur_int = ::sequence::reduce(in, d, minDur());
        auto min_dur = std::get<TEDGESLICE_END_TIME>(min_dur_int) -
                       std::get<TEDGESLICE_START_TIME>(min_dur_int);
        auto max_dur_int = ::sequence::reduce(in, d, maxDur());
        auto max_dur = (std::get<TEDGESLICE_END_TIME>(max_dur_int) -
                        std::get<TEDGESLICE_START_TIME>(max_dur_int)) +
                       1;  // open-ended
        auto n_bins = NumberOfBins(d);

        in_hist2d_[i] = std::make_unique<stats::DensityHistogram2D<Timestamp>>(
            n_bins, min_st, max_st, min_dur, max_dur);
        auto& h = *in_hist2d_[i];
        // FIXME: put cilk_for back once I figure out why jemalloc deallocate
        // issue for large datasets if parallel inserts to histogram.
        // https://github.com/jemalloc/jemalloc/issues/1860
        // https://stackoverflow.com/questions/31102670/interpreting-valgrind-output-c
        for (uintT j = 0; j < d; j++) {
          const auto& t_edge = in[j];
          h.AddItem(std::get<TEDGESLICE_START_TIME>(t_edge),
                    std::get<TEDGESLICE_END_TIME>(t_edge) -
                        std::get<TEDGESLICE_START_TIME>(t_edge));
        }
        h.DoneFilling();

        free(in);  // FIXME: is it ok to free in though? It is used by TGER...
      }

    }  // cilk_for all vertices...
  }

  // Choose the corresponding heap type to use for TGER index based on the input
  // ordering predicate.
  //
  // TODO: need to do a better job documenting this. Currently it's only
  // described on a bug entry on the repo...
  HeapType selectHeapType(const ordering_predicates::PathStitchingOp& op) {
    HeapType ht;
    switch (op) {
      case ordering_predicates::PathStitchingOp::kNone:
        ht = HeapType::kMinHeap;
        break;
      case ordering_predicates::PathStitchingOp::kSucceeds:
        ht = HeapType::kMaxHeap;
        break;
      case ordering_predicates::PathStitchingOp::kStrictlySucceeds:
        ht = HeapType::kMaxHeap;
        break;
      // FIXME: overlaps is currently unsupported.
      case ordering_predicates::PathStitchingOp::kOverlaps:
        ht = HeapType::kMinHeap;
      default:
        ht = HeapType::kMinHeap;
        break;
    }

    return ht;
  }

 public:
  template <typename LigraVertex>
  explicit TemporalGraphV2(
      const graph<LigraVertex>& csr_graph,
      const ordering_predicates::PathStitchingOp& ordering_predicate =
          ordering_predicates::PathStitchingOp::kNone,
      bool should_use_pmem = false,
      size_t min_degree_cutoff = 2048 /* heuristic */,
      double max_selectivity = 0.3 /* heuristic */)
      : in_edges_(),
        out_edges_(),
        num_vertices_(csr_graph.n),
        num_edges_(csr_graph.m),
        ordering_predicate_(ordering_predicate),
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
    n_indexed_ = newA(uintT, n_workers);
    n_idx_accessed_ = newA(uintT, n_workers);
    n_all_access_ = newA(uintT, n_workers);
    n_idx_eligible_ = newA(uintT, n_workers);
    n_card_false_neg_ = newA(uintT, n_workers);
    n_card_false_pos_ = newA(uintT, n_workers);
    n_card_true_neg_ = newA(uintT, n_workers);
    n_card_true_pos_ = newA(uintT, n_workers);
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
  ~TemporalGraphV2() {
    size_t n_workers = __cilkrts_get_nworkers();
    uintT n_indexed = ::sequence::plusReduce(n_indexed_, n_workers);
    uintT n_idx_accessed =
        ::sequence::plusReduce(n_idx_accessed_, n_workers);
    uintT n_all_access = ::sequence::plusReduce(n_all_access_, n_workers);
    uintT n_idx_eligible =
        ::sequence::plusReduce(n_idx_eligible_, n_workers);
    uintT n_card_false_neg =
        ::sequence::plusReduce(n_card_false_neg_, n_workers);
    uintT n_card_false_pos =
        ::sequence::plusReduce(n_card_false_pos_, n_workers);
    uintT n_card_true_neg =
        ::sequence::plusReduce(n_card_true_neg_, n_workers);
    uintT n_card_true_pos =
        ::sequence::plusReduce(n_card_true_pos_, n_workers);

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
  uintT NumVertices() const { return num_vertices_; }
  uintT NumEdges() const { return num_edges_; }
  const ordering_predicates::PathStitchingOp& OrderingPredicate() const {
    return ordering_predicate_;
  }

  struct SpaceUsage {
  uint64_t tger_bytes = 0;
  uint64_t histogram_bytes = 0;
  uint64_t map_bytes = 0;
  uint64_t counters_bytes = 0;
  uint64_t object_bytes = 0;

  uint64_t indexed_out = 0;
  uint64_t indexed_in = 0;

  uint64_t TotalBytes() const {
    return tger_bytes + histogram_bytes +
           map_bytes + counters_bytes + object_bytes;
  }
};

SpaceUsage GetSpaceUsage() const {
  SpaceUsage s;

  s.object_bytes = sizeof(*this);

  // libstdc++-specific: includes RB-tree node metadata.
  using TGERMapNode =
      std::_Rb_tree_node<TGEREdges::value_type>;

  using HistMapNode =
      std::_Rb_tree_node<PerVertexDensityHist2D::value_type>;

  s.map_bytes =
      static_cast<uint64_t>(
          in_edges_.size() + out_edges_.size()) *
          sizeof(TGERMapNode) +
      static_cast<uint64_t>(
          in_hist2d_.size() + out_hist2d_.size()) *
          sizeof(HistMapNode);

  for (const auto& kv : out_edges_) {
    if (kv.second) {
      ++s.indexed_out;
      s.tger_bytes += kv.second->AllocatedBytes();
    }
  }

  for (const auto& kv : in_edges_) {
    if (kv.second) {
      ++s.indexed_in;
      s.tger_bytes += kv.second->AllocatedBytes();
    }
  }

  for (const auto& kv : out_hist2d_) {
    if (kv.second) {
      s.histogram_bytes += kv.second->SizeInBytes();
    }
  }

  for (const auto& kv : in_hist2d_) {
    if (kv.second) {
      s.histogram_bytes += kv.second->SizeInBytes();
    }
  }

  // Eight per-worker uintT arrays.
  s.counters_bytes =
      8ULL * __cilkrts_get_nworkers() * sizeof(uintT);

  return s;
}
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
  std::vector<TEdgeSlice> QueryOutgoingEdges(VertexId source_id,
                                             Timestamp max_heap,
                                             Timestamp min_BST,
                                             Timestamp max_BST) const {
    std::vector<TEdgeSlice> results;

    auto it = out_edges_.find(source_id);
    if (it == out_edges_.end() || it->second == nullptr) {
      return results;
    }

    return (it->second)->QueryParallelLocalArrays(max_heap, min_BST, max_BST);
  }

  // Applies function to source_id's outgoing edges within temporal query.
  //
  // XXX: This should only be called for vertices that have been indexed.
  // Do this by checking that its degree is higher than MinDegreeCutoff().
  template <class F, class G>
  void ApplyFunctionOutgoingEdges(VertexId source_id, F& f, G& g,
                                  Timestamp max_heap, Timestamp min_BST,
                                  Timestamp max_BST) const {
    auto it = out_edges_.find(source_id);
    if (it == out_edges_.end() || it->second == nullptr) {
      return;
    }

    (it->second)
        ->ApplyFunction<F, G>(source_id, f, g, max_heap, min_BST, max_BST);
  }

  // Retrieves dest_id's incoming edges that are within temporal query
  // interval.
  //
  // XXX: This should only be called for vertices that have been indexed by a
  // PST.  Do this by checking that its degree is higher than MinDegreeCutoff().
  std::vector<TEdgeSlice> QueryIncomingEdges(VertexId dest_id,
                                             Timestamp max_heap,
                                             Timestamp min_BST,
                                             Timestamp max_BST) const {
    std::vector<TEdgeSlice> results;

    auto it = in_edges_.find(dest_id);
    if (it == in_edges_.end() || it->second == nullptr) {
      return results;
    }

    return (it->second)->QueryParallelLocalArrays(max_heap, min_BST, max_BST);
  }

  // Applies function to dest_id's incoming edges within temporal query.
  //
  // XXX: This should only be called for vertices that have been indexed.
  // Do this by checking that its degree is higher than MinDegreeCutoff().
  template <class F, class G>
  void ApplyFunctionIncomingEdges(VertexId dest_id, F& f, G& g,
                                  Timestamp max_heap, Timestamp min_BST,
                                  Timestamp max_BST) const {
    auto it = in_edges_.find(dest_id);
    if (it == in_edges_.end() || it->second == nullptr) {
      return;
    }

    (it->second)
        ->ApplyFunction<F, G>(dest_id, f, g, max_heap, min_BST, max_BST);
  }

  // Decides whether to use PST index based on estimated selectivity of temporal
  // query.  If the number of edges satisfying the query is estimated to be
  // *low* (i.e., query is *highly* selective), then using the PST index should
  // be advantageous.  Otherwise, we should default to using a linear scan over
  // the CSR graph.
  bool ShouldUseOutIndex(VertexId source_id, Timestamp start_time,
                         Timestamp end_time) const {
    // Per-worker metrics entry.
    n_idx_eligible_[__cilkrts_get_worker_number()] += 1;

    auto it = out_hist2d_.find(source_id);

    // Shouldn't really happen: callers should check first if vertex is indexed
    // in the first place.
    if (it == out_hist2d_.end() || it->second == nullptr) {
      std::cerr << "ShouldUseOutIndex: vertex " << source_id
                << " not indexed.\n"
                << std::endl;
      return false;
    }

    // x is start time: [start_time, end_time], or [start_time, end_time+1)
   /* Timestamp x_start = start_time;
    Timestamp x_end = end_time + 1;

    // y is duration, and goes from 0 (min_duration) to query duration (end_time
    // - start_time). In other words: [0, duration + 1)
    Timestamp y_start = 0;
    Timestamp y_end = (end_time - start_time) + 1;*/
      Timestamp x_start = 0;
      Timestamp x_end = start_time + 1;

      // y is duration, and goes from 0 (min_duration) to query duration
      // (end_time
      // - start_time). In other words: [0, duration + 1)
      Timestamp y_start = end_time;
      Timestamp y_end = 1999999999;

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

    // Tell it to use the index even if histogram thinks it has 0 entries.
    if (!selectivity.has_value()) {
      return true;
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
  bool ShouldUseInIndex(VertexId dest_id, Timestamp start_time,
                        Timestamp end_time) const {
    // Per-worker metrics entry.
    n_idx_eligible_[__cilkrts_get_worker_number()] += 1;

    auto it = in_hist2d_.find(dest_id);

    // Shouldn't really happen: callers should check first if vertex is indexed
    // in the first place.
    if (it == in_hist2d_.end() || it->second == nullptr) {
      std::cerr << "ShouldUseInIndex: vertex " << dest_id << " is not indexed."
                << std::endl;
      return false;
    }

    // x is start time: [start_time, end_time], or [start_time, end_time+1)
    /*Timestamp x_start = start_time;
    Timestamp x_end = end_time + 1;

    // y is duration, and goes from 0 (min_duration) to query duration (end_time
    // - start_time). In other words: [0, duration + 1)
    Timestamp y_start = 0;
    Timestamp y_end = (end_time - start_time) + 1;*/
    Timestamp x_start = 0;
      Timestamp x_end = start_time + 1;

      // y is duration, and goes from 0 (min_duration) to query duration
      // (end_time
      // - start_time). In other words: [0, duration + 1)
      Timestamp y_start = end_time;
      Timestamp y_end = 1999999999;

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

    // Tell it to use the index even if histogram has 0 entries.
    if (!selectivity.has_value()) {
      return true;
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
  CalculateOutCardinalityEstimatorAccuracy(Timestamp start_time,
                                           Timestamp end_time) {
    int* errors = newA(int, num_vertices_);
    int* abs_errors = newA(int, num_vertices_);

    cilk_for(uintT i = 0; i < num_vertices_; i++) {
      errors[i] = -1;
      abs_errors[i] = -1;
    }

    cilk_for(uintT source_id = 0; source_id < num_vertices_; source_id++) {
      // Get estimate using hist2d.
      auto it_h = out_hist2d_.find(source_id);

      // Not every vertex has outgoing edges, which implies it may not have a
      // histogram built for it.
      if (it_h == out_hist2d_.end() || it_h->second == nullptr) {
        continue;
      }

      // x is start time: [start_time, end_time], or [start_time, end_time+1)
      /*Timestamp x_start = start_time;
      Timestamp x_end = end_time + 1;

      // y is duration, and goes from 0 (min_duration) to query duration
      // (end_time
      // - start_time). In other words: [0, duration + 1)
      Timestamp y_start = 0;
      Timestamp y_end = (end_time - start_time) + 1;*/
      Timestamp x_start = 0;
      Timestamp x_end = start_time + 1;

      // y is duration, and goes from 0 (min_duration) to query duration
      // (end_time
      // - start_time). In other words: [0, duration + 1)
      Timestamp y_start = end_time;
      Timestamp y_end = 1999999999;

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
              ->CountResults(end_time /* max_heap */, start_time /* min_BST*/,
                             end_time + 1 /* max_BST*/);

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
    int pct50 = nn_e / 2;
    int pct95 = static_cast<int>(round((nn_e * 95.0) / 100.0));
    int pct99 = static_cast<int>(round((nn_e * 99.0) / 100.0));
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

#endif  // CORE_TEMPORAL_GRAPH_V2_H_
