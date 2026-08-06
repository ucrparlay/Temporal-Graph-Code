#ifndef TEMPORAL_LIGRA_APP_V2_H_
#define TEMPORAL_LIGRA_APP_V2_H_

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "core/TuningConstants.h"
#include "ligra/ligra_app.h"

#include <iostream>
#include <limits>

namespace temporal_ligra {

class TemporalEdgeMapV2 {
 private:
  const core::TemporalGraphV2& t_graph_;

 public:
  TemporalEdgeMapV2(const core::TemporalGraphV2& t_graph) : t_graph_(t_graph) {}

  // ------ Index-based versions of decodeOut / decodeIn Ligra functions ------
  //
  // Used by temporalEdgeMapDenseForward. For each out-neighbor satisfying cond,
  // call updateAtomic. See decodeOutNgh in ligra/vertex.h and
  // ligra/compressedVertex.h
  template <class F, class G>
  inline void indexDecodeOutNgh(long i, F& f, G& g) {
    // std::cerr << "--> indexDecodeOutNgh\n";

    // TODO: handle ordering predicate processing.
    /*
        if (t_graph_.OrderingPredicate() ==
            core::ordering_predicates::PathStitchingOp::kSucceeds) {
        }
    */

    // TODO(jmftrindade): each app should restrict the semantics of the temporal
    // query they need as it relates to the next vertex in the path. Here we use
    // a generic filter that keeps only edges within the input query interval.
    //
    // Time intervals are stored as (X,Y), where X is start_time and Y is
    // end_time. So if the query asks for a time range of
    // [start_time, end_time], it is safe to filter out any edges outside
    // of the box (-INF, end_time] x [start_time, end_time+1).

    // clang-format off
//    t_graph_.ApplyFunctionOutgoingEdges(
  //      i,                  /* src_id*/
    //    f,                  /* function */
      //  g,                  /* graph */
     //   f.QueryEndTime,     /* max_heap */
     //   f.QueryStartTime,   /* min_BST */
     //   f.QueryEndTime + 1  /* max_BST */);
        t_graph_.ApplyFunctionOutgoingEdges(
        i,                  /* src_id*/
        f,                  /* function */
        g,                  /* graph */
        f.QueryStartTime,     /* max_heap */
        f.QueryEndTime,   /* min_BST */
        1999999999 /* max_BST */);
    // clang-format on
  }

  // Used by temporalEdgeMapSparse. For each out-neighbor satisfying cond, call
  // updateAtomic. See decodeOutNgh in ligra/vertex.h and
  // ligra/compressedVertex.h
  template <class F, class G>
  inline void indexDecodeOutNghSparse(long i, uintT o, F& f, G& g) {
    // std::cerr << "--> indexDecodeOutNgh\n";

    // XXX: each app should restrict the semantics of the temporal query
    // they need as it relates to the next vertex in the path. Here we
    // use a generic filter that keeps only edges within the input
    // query interval.
    //
    // Time intervals are stored as (X,Y), where X is start_time and Y is
    // end_time. So if the query asks for a time range of
    // [start_time, end_time], it is safe to filter out any edges outside
    // of the box (-INF, end_time] x [start_time, end_time+1).

    // clang-format off
    //auto out_edges = t_graph_.QueryOutgoingEdges(
    //  i                   /* src_id */,
    //  f.QueryEndTime      /* max_heap */,
    //  f.QueryStartTime    /* min_BST */,
     // f.QueryEndTime + 1  /* max_BST */);
     auto out_edges = t_graph_.QueryOutgoingEdges(
      i                   /* src_id */,
      f.QueryStartTime      /* max_heap */,
      f.QueryEndTime    /* min_BST */,
      1999999999  /* max_BST */);
    // clang-format on

    // Inline version of vertex::decodeOutNgh that uses the PST query results:
    uintE out_deg = out_edges.size();
    granular_for(j, 0, out_deg, (out_deg > core::kTuningGrainSize), {
      auto interval = out_edges[j];
      core::VertexId ngh = core::Vertex(interval);
      core::Timestamp start_time = core::StartTime(interval);
      core::Timestamp end_time = core::EndTime(interval);
      core::EdgeWeight out_weight = core::Weight(interval);

      if (f.cond(ngh)) {
        auto m = f.updateAtomic(i, ngh, out_weight, start_time, end_time);
        g(ngh, o + j, m);
      } else {
        g(ngh, o + j);
      }
    });  // end granular_for
  }

  template <class vertex, class F, class G, class VS>
  inline void indexDecodeInNghBreakEarly(vertex* v, long v_id, VS& vertexSubset,
                                         F& f, G& g, bool parallel = 0) {
    // std::cerr << "--> indexDecodeInNghBreakEarly\n";

    // XXX this is the parallelism threshold. We're also assuming here that
    // this is smaller than the "should we use the index for this vertex?"
    // threshold.  See TemporalGraphV2.h for the actual index threshold.
    uintE thresh = core::kTuningGrainSize;

    uintE d = v->getInDegree();
    if (!parallel || d < thresh) {
      // std::cerr << "-> skipping parallel computation!\n";
      for (size_t j = 0; j < d; j++) {
        uintE ngh = v->getInNeighbor(j);
        if (vertexSubset.isIn(ngh)) {
          auto m = f.update(ngh, v_id, v->getInWeight(j), v->getInStartTime(j),
                            v->getInEndTime(j));
          g(v_id, m);
        }
        if (!f.cond(v_id)) break;
      }
    } else {
      // We have vertex degree large enough to use the index...
      if (d >= t_graph_.MinDegreeCutoff() &&
          t_graph_.ShouldUseInIndex(v_id, f.QueryStartTime,
                                    f.QueryEndTime)) {
        // clang-format off
        //t_graph_.ApplyFunctionIncomingEdges(
        //  v_id,               /* dest_id */
         // f,                  /* function */
         // g,                  /* graph */
       //   f.QueryEndTime,     /* max_heap */
          //f.QueryStartTime,   /* min_BST */
          //f.QueryEndTime + 1  /* max_BST */);
          t_graph_.ApplyFunctionIncomingEdges(
            v_id,               /* dest_id */
            f,                  /* function */
            g,                  /* graph */
            f.QueryStartTime,     /* max_heap */
            f.QueryEndTime,   /* min_BST */
            1999999999/* max_BST */);
        // clang-format on
      } else {
        // Otherwise we go with CSR.
        parallel_for(size_t j = 0; j < d; j++) {
          uintE ngh = v->getInNeighbor(j);
          if (vertexSubset.isIn(ngh)) {
            auto m = f.updateAtomic(ngh, v_id, v->getInWeight(j),
                                    v->getInStartTime(j), v->getInEndTime(j));
            g(v_id, m);
          }
        }
      }
    }
  }
  // ------ Index-based versions of decodeOut / decodeIn Ligra functions ------

  // Version of edgeMapSparse that maps over the one-hop frontier and returns
  // it as sparse array. Only edges that are in the query interval are
  // returned. "sparse" -> loops through outgoing neighbors of frontier
  // vertices. "dense"  -> loops through incoming neighbors of all vertices.
  template <class vertex, class VS, class F>
  vertexSubset temporalEdgeMap(graph<vertex>& GA, VS& vs, F f,
                               intT threshold = -1, const flags& fl = 0) {
    // Regular temporalEdgeMap stores no extra data per vertex (pbbs::empty).
    return temporalEdgeMapData<pbbs::empty>(GA, vs, f, threshold, fl);
  }

  // Decides on sparse or dense based on number of nonzeros in the active
  // vertices.
  template <class data, class vertex, class VS, class F>
  vertexSubsetData<data> temporalEdgeMapData(graph<vertex>& GA, VS& vs, F f,
                                             intT sparsity_threshold = -1,
                                             const flags& fl = 0) {
    // std::cerr << "->temporalEdgeMapData" << std::endl;

    long num_vertices = GA.n;
    long num_edges = GA.m;
    long m = vs.numNonzeros();

    if (sparsity_threshold == -1) {
      if (num_edges > 20) {
        sparsity_threshold = num_edges / 20;
      } else {
        // num edges is too small, use smaller threshold instead
        sparsity_threshold = 1;
      }
    }

    vertex* G = GA.V;
    if (num_vertices != vs.numRows()) {
      std::cout << "temporalEdgeMap: Sizes Don't match" << std::endl;
      abort();
    }

    // If we got an empty vertex subset, return empty one with the expected
    // size.
    if (vs.size() == 0) {
      return vertexSubsetData<data>(num_vertices);
    }

    uintT* degrees = NULL;
    vertex* frontier_vertices = NULL;
    uintT out_degrees = 0;
    if (sparsity_threshold > 0) {
      vs.toSparse();
      degrees = newA(uintT, m);
      frontier_vertices = newA(vertex, m);
      {
        // For each vertex already in the subset...
        cilk_for(size_t i = 0; i < m; i++) {
          uintE v_id = vs.vtx(i);
          vertex v = G[v_id];
          degrees[i] = v.getOutDegree();
          frontier_vertices[i] = v;
        }
      }

      out_degrees = ligra::sequence::plusReduce(degrees, m);
      if (out_degrees == 0) {
        return vertexSubsetData<data>(num_vertices);
      }
    }

    bool is_dense = !(fl & no_dense) && (m + out_degrees > sparsity_threshold);

    if (is_dense) {
      if (degrees) {
        free(degrees);
      }

      if (frontier_vertices) {
        free(frontier_vertices);
      }

      vs.toDense();
      return (fl & dense_forward)
                 ? temporalEdgeMapDenseForward<data, vertex, VS, F>(GA, vs, f,
                                                                    fl)
                 : temporalEdgeMapDense<data, vertex, VS, F>(GA, vs, f, fl);
    } else {
      auto vs_out =
          (should_output(fl) && fl & sparse_no_filter)
              ? temporalEdgeMapSparse_no_filter<data, vertex, VS, F>(
                    GA, frontier_vertices, vs, degrees, vs.numNonzeros(), f, fl)
              : temporalEdgeMapSparse<data, vertex, VS, F>(
                    GA, frontier_vertices, vs, degrees, vs.numNonzeros(), f,
                    fl);
      if (degrees) {
        free(degrees);
      }
      if (frontier_vertices) {
        free(frontier_vertices);
      }
      return vs_out;
    }
  }

  // Temporal version of ligra's edgeMapDenseForward.
  template <class data, class vertex, class VS, class F>
  vertexSubsetData<data> temporalEdgeMapDenseForward(graph<vertex>& GA, VS& vs,
                                                     F& f, const flags fl) {
    // std::cerr << "-> temporalEdgeMapDenseForward" << std::endl;

    using D = tuple<bool, data>;
    long n = GA.n;
    vertex* G = GA.V;

    if (should_output(fl)) {
      D* next = newA(D, n);
      auto g = get_emdense_forward_gen<data>(next);

      // Initialize.
      cilk_for(long i = 0; i < n; i++) { std::get<0>(next[i]) = 0; }

      // For each vertex in the frontier, call updateAtomic for all its
      // outgoing neighbors (via decodeOutNgh).
      cilk_for(long i = 0; i < n; i++) {
        if (vs.isIn(i)) {
          // Selection of whether to use the index is based on cost model. See
          // TemporalGraphV2's ShouldUseOutIndex for details.
          uintE d = G[i].getOutDegree();

          // if (d == 0) {
          //  continue;
          //}

          if (d >= t_graph_.MinDegreeCutoff() &&
              t_graph_.ShouldUseOutIndex(i, f.QueryStartTime,
                                         f.QueryEndTime)) {
            indexDecodeOutNgh(i, f, g);
          } else {
            // Otherwise we go with regular scan over all outgoing edges that
            // match predicate.
            G[i].decodeOutNgh(i, f, g);

          }  // end if (d meets indexing threshold)
        }    // end if (vs.isIn())
      }      // end cilk_for
      return vertexSubsetData<data>(n, next);
    } else {
      auto g = get_emdense_forward_nooutput_gen<data>();
      std::cerr << "->> temporalEdgeMapDenseForward: no output" << std::endl;
      cilk_for(long i = 0; i < n; i++) {
        if (vs.isIn(i)) {
          // Selection of whether to use the index is based on cost model. See
          // TemporalGraphV2's ShouldUseOutIndex for details.
          uintE d = G[i].getOutDegree();

          // if (d == 0) {
          //  continue;
          //}

          if (d >= t_graph_.MinDegreeCutoff() &&
              t_graph_.ShouldUseOutIndex(i, f.QueryStartTime,
                                         f.QueryEndTime )) {
            // std::cerr << "-> picked index!" << std::endl;
            indexDecodeOutNgh(i, f, g);
          } else {
            // Otherwise we go with regular scan over all outgoing
            // edges that match predicate.
            G[i].decodeOutNgh(i, f, g);

          }  // end if (d meets indexing threshold)
        }    // end if (vs.isIn())
      }      // end cilk_for
      return vertexSubsetData<data>(n);
    }
  }

  // Temporal version of Ligra's edgeMapDense (see ligra/ligra_app.h).
  template <class data, class vertex, class VS, class F>
  vertexSubsetData<data> temporalEdgeMapDense(graph<vertex> GA,
                                              VS& vertexSubset, F& f,
                                              const flags fl) {
    // std::cerr << "-> temporalEdgeMapDense" << std::endl;

    using D = tuple<bool, data>;
    long n = GA.n;
    vertex* G = GA.V;
    if (should_output(fl)) {
      D* next = newA(D, n);
      auto g = get_emdense_gen<data>(next);
      parallel_for(long v = 0; v < n; v++) {
        std::get<0>(next[v]) = 0;
        if (f.cond(v)) {
          indexDecodeInNghBreakEarly(&G[v], v, vertexSubset, f, g,
                                     fl & dense_parallel);
        }
      }
      return vertexSubsetData<data>(n, next);
    } else {
      auto g = get_emdense_nooutput_gen<data>();
      parallel_for(long v = 0; v < n; v++) {
        if (f.cond(v)) {
          indexDecodeInNghBreakEarly(&G[v], v, vertexSubset, f, g,
                                     fl & dense_parallel);
        }
      }
      return vertexSubsetData<data>(n);
    }
  }

  // Temporal version of Ligra's edgeMapSparse (see ligra/ligra_app.h).
  template <class data, class vertex, class VS, class F>
  vertexSubsetData<data> temporalEdgeMapSparse(graph<vertex>& GA,
                                               vertex* frontier_vertices,
                                               VS& indices, uintT* degrees,
                                               uintT m, F& f, const flags fl) {
    // std::cerr << "-> temporalEdgeMapSparse" << std::endl;

    using S = tuple<uintE, data>;
    long n = indices.n;
    S* out_edges;
    long out_edge_count = 0;

    if (should_output(fl)) {
      uintT* offsets = degrees;
      out_edge_count = ligra::sequence::plusScan(offsets, offsets, m);

      out_edges = newA(S, out_edge_count);
      auto g = get_emsparse_gen<data>(out_edges);
      cilk_for(size_t i = 0; i < m; i++) {
        uintT v = indices.vtx(i);
        uintT o = offsets[i];
        vertex vert = frontier_vertices[i];
        uintT d = vert.getOutDegree();

        // Both vert and v are referring to the current frontier vertex. "v"
        // seems to be the index for it, while "vert" is the actual vertex
        // object.
        vert.decodeOutNghSparse(v, o, f, g);
        /*
                // if (d == 0) {
                //  continue;
                //}

                if (d >= t_graph_.MinDegreeCutoff() &&
                    t_graph_.ShouldUseOutIndex(v, f.QueryStartTime,
                                               f.QueryEndTime + 1)) {
                  indexDecodeOutNghSparse(v, o, f, g);
                } else {
                  // Both vert and v are referring to the current frontier
                  // vertex. "v"
                  // seems to be the index for it, while "vert" is the actual
                  // vertex
                  // object.
                  vert.decodeOutNghSparse(v, o, f, g);
                }
        */
      }
    } else {
      auto g = get_emsparse_nooutput_gen<data>();
    //  std::cerr << "->> temporalEdgeMapSparse without output" << std::endl;
      cilk_for(size_t i = 0; i < m; i++) {
        uintT v = indices.vtx(i);
        vertex vert = frontier_vertices[i];
        uintT d = vert.getOutDegree();

        // Both vert and v are referring to the current frontier vertex. "v"
        // seems to be the index for it, while "vert" is the actual vertex
        // object.
        vert.decodeOutNghSparse(v, 0, f, g);
        /*
                // if (d == 0) {
                //  continue;
                //}

                if (d >= t_graph_.MinDegreeCutoff() &&
                    t_graph_.ShouldUseOutIndex(v, f.QueryStartTime,
                                               f.QueryEndTime + 1)) {
                  indexDecodeOutNghSparse(v, 0, f, g);
                } else {
                  // Both vert and v are referring to the current frontier
                  // vertex. "v"
                  // seems to be the index for it, while "vert" is the actual
                  // vertex
                  // object.
                  vert.decodeOutNghSparse(v, 0, f, g);
                }
        */
      }
    }

    if (should_output(fl)) {
      S* next_indices = newA(S, out_edge_count);
      if (fl & remove_duplicates) {
        if (GA.flags == NULL) {
          GA.flags = newA(uintE, n);
          cilk_for(long i = 0; i < n; i++) { GA.flags[i] = UINT_E_MAX; }
        }
        auto get_key = [&](size_t i) -> uintE& {
          return std::get<0>(out_edges[i]);
        };
        remDuplicates(get_key, GA.flags, out_edge_count, n);
      }

      auto p = [](tuple<uintE, data>& v) {
        return std::get<0>(v) != UINT_E_MAX;
      };
      size_t next_M = pbbs::filterf(out_edges, next_indices, out_edge_count, p);

      free(out_edges);
      return vertexSubsetData<data>(n, next_M, next_indices);
    } else {
      return vertexSubsetData<data>(n);
    }
  }

  // Temporal version of Ligra's edgeMapSparse_no_filter (see
  // ligra/ligra_app.h).
  template <class data, class vertex, class VS, class F>
  vertexSubsetData<data> temporalEdgeMapSparse_no_filter(
      graph<vertex>& GA, vertex* frontierVertices, VS& indices, uintT* offsets,
      uintT m, F& f, const flags fl) {
    // std::cerr << "-> temporalEdgeMapSparse_no_filter" << std::endl;

    using S = tuple<uintE, data>;
    long n = indices.n;
    long outEdgeCount = ligra::sequence::plusScan(offsets, offsets, m);
    S* outEdges = newA(S, outEdgeCount);

    auto g = get_emsparse_no_filter_gen<data>(outEdges);

    // binary-search into scan to map workers->chunks
    size_t b_size = 10000;
    size_t n_blocks = nblocks(outEdgeCount, b_size);

    uintE* cts = newA(uintE, n_blocks + 1);
    size_t* block_offs = newA(size_t, n_blocks + 1);

    auto offsets_m =
        make_in_imap<uintT>(m, [&](size_t i) { return offsets[i]; });
    auto lt = [](const uintT& l, const uintT& r) { return l < r; };
    parallel_for(size_t i = 0; i < n_blocks; i++) {
      size_t s_val = i * b_size;
      block_offs[i] = pbbs::binary_search(offsets_m, s_val, lt);
    }
    block_offs[n_blocks] = m;
    parallel_for(size_t i = 0; i < n_blocks; i++) {
      if ((i == n_blocks - 1) || block_offs[i] != block_offs[i + 1]) {
        // start and end are offsets in [m]
        size_t start = block_offs[i];
        size_t end = block_offs[i + 1];
        uintT start_o = offsets[start];
        uintT k = start_o;
        for (size_t j = start; j < end; j++) {
          uintE v = indices.vtx(j);
          size_t num_in = frontierVertices[j].decodeOutNghSparseSeq(v, k, f, g);
          k += num_in;
        }
        cts[i] = (k - start_o);
      } else {
        cts[i] = 0;
      }
    }

    long outSize = ligra::sequence::plusScan(cts, cts, n_blocks);
    cts[n_blocks] = outSize;

    S* out = newA(S, outSize);

    parallel_for(size_t i = 0; i < n_blocks; i++) {
      if ((i == n_blocks - 1) || block_offs[i] != block_offs[i + 1]) {
        size_t start = block_offs[i];
        size_t start_o = offsets[start];
        size_t out_off = cts[i];
        size_t block_size = cts[i + 1] - out_off;
        for (size_t j = 0; j < block_size; j++) {
          out[out_off + j] = outEdges[start_o + j];
        }
      }
    }
    free(outEdges);
    free(cts);
    free(block_offs);

    if (fl & remove_duplicates) {
      if (GA.flags == NULL) {
        GA.flags = newA(uintE, n);
        parallel_for(size_t i = 0; i < n; i++) { GA.flags[i] = UINT_E_MAX; }
      }
      auto get_key = [&](size_t i) -> uintE& { return std::get<0>(out[i]); };
      remDuplicates(get_key, GA.flags, outSize, n);
      S* nextIndices = newA(S, outSize);
      auto p = [](tuple<uintE, data>& v) {
        return std::get<0>(v) != UINT_E_MAX;
      };
      size_t nextM = pbbs::filterf(out, nextIndices, outSize, p);
      free(out);
      return vertexSubsetData<data>(n, nextM, nextIndices);
    }
    return vertexSubsetData<data>(n, outSize, out);
  }
};

}  // namespace temporal_ligra

#endif  // TEMPORAL_LIGRA_APP_V2_H_
