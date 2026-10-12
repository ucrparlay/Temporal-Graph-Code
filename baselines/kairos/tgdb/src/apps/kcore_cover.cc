#define WEIGHTED_TEMPORAL 1

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "core/OrderingPredicates.h"
#include "core/TemporalGraphV2.h"
#include "temporal_ligra/TemporalLigraAppV2.h"

#include "pbbs/common/gettime.h"

timer t0, t1;

struct CollectTemporalNeighbors {
  size_t* Offsets;
  size_t* WriteCounts;
  uintE* Neighbors;

  time_t QueryStartTime;
  time_t QueryEndTime;

  CollectTemporalNeighbors(size_t* _Offsets,
                           size_t* _WriteCounts,
                           uintE* _Neighbors,
                           time_t _QueryStartTime,
                           time_t _QueryEndTime)
      : Offsets(_Offsets),
        WriteCounts(_WriteCounts),
        Neighbors(_Neighbors),
        QueryStartTime(_QueryStartTime),
        QueryEndTime(_QueryEndTime) {}

  inline bool valid(intE edge_start_time,
                    intE edge_end_time) const {
    return core::ordering_predicates::Contains<intE>()(
        edge_start_time,
        edge_end_time,
        QueryStartTime,
        QueryEndTime);
  }

  inline void insert(uintE s, uintE d) {
    size_t pos =
        __atomic_fetch_add(
            &WriteCounts[s],
            (size_t)1,
            __ATOMIC_RELAXED);

    // We reserve GA.V[s].getOutDegree() slots for s, so a valid
    // temporal subset can never exceed this capacity.
    assert(Offsets[s] + pos < Offsets[s + 1]);

    Neighbors[Offsets[s] + pos] = d;
  }

  inline bool update(uintE s,
                     uintE d,
                     intE edge_weight,
                     intE edge_start_time,
                     intE edge_end_time) {
    if (!valid(edge_start_time, edge_end_time)) {
      return false;
    }

    insert(s, d);

    // no_output is used, so the return value does not need to
    // generate a vertexSubset.
    return false;
  }

  inline bool updateAtomic(uintE s,
                           uintE d,
                           intE edge_weight,
                           intE edge_start_time,
                           intE edge_end_time) {
    if (!valid(edge_start_time, edge_end_time)) {
      return false;
    }

    insert(s, d);
    return false;
  }

  inline bool cond(uintE d) {
    return true;
  }

  inline intE previousEndTime(uintE d) {
    return QueryStartTime;
  }
};

struct HBBuckets {
  static constexpr intE NUM_BUCKETS = 16;

  long n;
  intE block_start;

  uintE* data;
  std::atomic<size_t>* counts;

  HBBuckets(long _n,
            intE _block_start,
            uintE* _data,
            std::atomic<size_t>* _counts)
      : n(_n),
        block_start(_block_start),
        data(_data),
        counts(_counts) {}

  inline void reset(intE new_block_start) {
    block_start = new_block_start;

    for (intE i = 0; i < NUM_BUCKETS; ++i) {
      counts[i].store(0, std::memory_order_relaxed);
    }
  }

  inline void insert(uintE v, intE degree) {
    if (degree < block_start ||
        degree >= block_start + NUM_BUCKETS) {
      return;
    }

    intE bucket = degree - block_start;

    size_t pos =
        counts[bucket].fetch_add(
            1,
            std::memory_order_relaxed);

    assert(pos < (size_t)n);

    data[(size_t)bucket * (size_t)n + pos] = v;
  }

  inline size_t take(intE bucket) {
    return counts[bucket].exchange(
        0,
        std::memory_order_relaxed);
  }

  inline uintE* bucket_data(intE bucket) {
    return data + (size_t)bucket * (size_t)n;
  }
};


inline bool BoundedDegreeDecrement(intE* Degrees,
                                   uintE v,
                                   intE peel_degree,
                                   intE* new_degree_out) {
  intE old_degree =
      __atomic_load_n(
          &Degrees[v],
          __ATOMIC_RELAXED);

  while (old_degree > peel_degree) {
    intE new_degree = old_degree - 1;

    if (__atomic_compare_exchange_n(
            &Degrees[v],
            &old_degree,
            new_degree,
            false,
            __ATOMIC_RELAXED,
            __ATOMIC_RELAXED)) {

      *new_degree_out = new_degree;
      return true;
    }

    // If CAS fails, old_degree is automatically reloaded with
    // the current value.
  }

  return false;
}


template <class vertex>
void Compute(const core::TemporalGraphV2& t_graph,
             graph<vertex>& GA,
             time_t start_time,
             time_t end_time) {
  const long n = GA.n;

  if (n == 0) {
    std::cout << "largestCore was 0" << std::endl;
    return;
  }

  auto edge_map =
      temporal_ligra::TemporalEdgeMapV2(t_graph);


  size_t* offsets =
      newA(size_t, (size_t)n + 1);

  offsets[0] = 0;

  for (long u = 0; u < n; ++u) {
    offsets[u + 1] =
        offsets[u] +
        (size_t)GA.V[u].getOutDegree();
  }

  const size_t total_edge_slots = offsets[n];

  uintE* temporal_neighbors =
      newA(uintE, total_edge_slots);

  size_t* write_counts =
      newA(size_t, n);

  parallel_for(long u = 0; u < n; ++u) {
    write_counts[u] = 0;
  }


  // ==========================================================
  // STEP 2.
  //
  // Create all-vertex frontier and ask Kairos to enumerate the
  // temporal edges satisfying the query.
  // ==========================================================

  bool* all_active =
      newA(bool, n);

  parallel_for(long u = 0; u < n; ++u) {
    all_active[u] = true;
  }

  vertexSubset AllVertices(n, n, all_active);

  edge_map.temporalEdgeMap(
      GA,
      AllVertices,
      CollectTemporalNeighbors(
          offsets,
          write_counts,
          temporal_neighbors,
          start_time,
          end_time),
      -1,
      no_output);

  AllVertices.del();

  uintE* NeighborCounts =
      newA(uintE, n);

  intE* Degrees =
      newA(intE, n);

  parallel_for(long u = 0; u < n; ++u) {
    size_t count = write_counts[u];

    uintE* begin =
        temporal_neighbors + offsets[u];

    uintE* end =
        begin + count;

    std::sort(begin, end);

    uintE* unique_end =
        std::unique(begin, end);

    size_t unique_count =
        (size_t)(unique_end - begin);

    NeighborCounts[u] =
        (uintE)unique_count;

    Degrees[u] =
        (intE)unique_count;
  }

  free(write_counts);

  uintE* coreNumbers =
      newA(uintE, n);

  uint8_t* active =
      newA(uint8_t, n);

  uint8_t* peeled =
      newA(uint8_t, n);

  parallel_for(long u = 0; u < n; ++u) {
    coreNumbers[u] = 0;
    active[u] = 1;
    peeled[u] = 0;
  }

  constexpr intE NUM_BUCKETS =
      HBBuckets::NUM_BUCKETS;

  const size_t bucket_storage_size =
      (size_t)NUM_BUCKETS * (size_t)n;

  uintE* bucket_storage =
      newA(uintE, bucket_storage_size);

  std::atomic<size_t> bucket_counts[NUM_BUCKETS];

  for (intE i = 0; i < NUM_BUCKETS; ++i) {
    bucket_counts[i].store(
        0,
        std::memory_order_relaxed);
  }

  // One reusable packed frontier.
  uintE* frontier =
      newA(uintE, n);

  intE k = 0;

  long active_count = n;

  while (active_count > 0) {

    std::atomic<intE> min_degree_atomic(
        std::numeric_limits<intE>::max());

    parallel_for(long v = 0; v < n; ++v) {
      if (!active[v]) {
        continue;
      }

      intE d =
          __atomic_load_n(
              &Degrees[v],
              __ATOMIC_RELAXED);

      intE current =
          min_degree_atomic.load(
              std::memory_order_relaxed);

      while (d < current &&
             !min_degree_atomic.compare_exchange_weak(
                 current,
                 d,
                 std::memory_order_relaxed,
                 std::memory_order_relaxed)) {
      }
    }

    intE min_degree =
        min_degree_atomic.load(
            std::memory_order_relaxed);

    if (min_degree ==
        std::numeric_limits<intE>::max()) {
      break;
    }

    if (min_degree >= k + NUM_BUCKETS) {
      k =
          (min_degree / NUM_BUCKETS) *
          NUM_BUCKETS;
    }


    HBBuckets buckets(
        n,
        k,
        bucket_storage,
        bucket_counts);

    buckets.reset(k);

    parallel_for(long v = 0; v < n; ++v) {
      if (!active[v]) {
        continue;
      }

      intE d =
          __atomic_load_n(
              &Degrees[v],
              __ATOMIC_RELAXED);

      if (d >= k &&
          d < k + NUM_BUCKETS) {
        buckets.insert(
            (uintE)v,
            d);
      }
    }


    for (intE i = 0;
         i < NUM_BUCKETS;
         ++i) {

      const intE peel_degree =
          k + i;

      while (true) {
        size_t frontier_size =
            buckets.take(i);

        if (frontier_size == 0) {
          break;
        }

        assert(frontier_size <=
               (size_t)n);

        uintE* current_bucket =
            buckets.bucket_data(i);

        parallel_for(long j = 0;
                     j < (long)frontier_size;
                     ++j) {
          frontier[j] =
              current_bucket[j];
        }

        parallel_for(long j = 0;
                     j < (long)frontier_size;
                     ++j) {

          uintE u = frontier[j];
          if (__atomic_load_n(
                  &Degrees[u],
                  __ATOMIC_RELAXED) !=
              peel_degree) {
            continue;
          }

          if (!__sync_bool_compare_and_swap(
                  &peeled[u],
                  (uint8_t)0,
                  (uint8_t)1)) {
            continue;
          }

          coreNumbers[u] =
              (uintE)peel_degree;

          const size_t begin =
              offsets[u];

          const uintE count =
              NeighborCounts[u];

          for (uintE jj = 0;
               jj < count;
               ++jj) {

            uintE v =
                temporal_neighbors[
                    begin + (size_t)jj];

            if (!active[v]) {
              continue;
            }

            if (__atomic_load_n(
                    &peeled[v],
                    __ATOMIC_RELAXED)) {
              continue;
            }

            intE new_degree;

            bool succeeded =
                BoundedDegreeDecrement(
                    Degrees,
                    v,
                    peel_degree,
                    &new_degree);

            if (!succeeded) {
              continue;
            }

            if (new_degree >= k &&
                new_degree <
                    k + NUM_BUCKETS) {

              buckets.insert(
                  v,
                  new_degree);
            }
          }
        }
      }
    }

    const intE cutoff =
        k + NUM_BUCKETS;

    std::atomic<long> next_active_count(0);

    parallel_for(long v = 0; v < n; ++v) {
  if (active[v]) {
    intE d =
        __atomic_load_n(
            &Degrees[v],
            __ATOMIC_RELAXED);

    if (!peeled[v] &&
        d >= cutoff) {

      active[v] = 1;

      next_active_count.fetch_add(
          1,
          std::memory_order_relaxed);

    } else {
      active[v] = 0;
    }
  }
}

    active_count =
        next_active_count.load(
            std::memory_order_relaxed);

    k = cutoff;
  }

  uintE largestCore = 0;

  for (long v = 0; v < n; ++v) {
    if (coreNumbers[v] > largestCore) {
      largestCore =
          coreNumbers[v];
    }
  }

  std::cout
      << "largestCore was "
      << largestCore
      << std::endl;

  free(frontier);

  free(bucket_storage);

  free(peeled);
  free(active);

  free(coreNumbers);
  free(Degrees);

  free(NeighborCounts);

  free(temporal_neighbors);
  free(offsets);
}

int parallel_main(int argc, char* argv[]) {
  using namespace core;

  if (argc != 4) {
    std::cerr
        << "Usage: "
        << argv[0]
        << " input_file start_time end_time"
        << std::endl;

    std::cerr
        << " input_file    - input temporal graph file "
           "(Ligra format)"
        << std::endl;

    std::cerr
        << " start_time    - start time of temporal K-Core"
        << std::endl;

    std::cerr
        << " end_time      - end time of temporal K-Core"
        << std::endl;

    return 0;
  }

  time_t start_time =
      (time_t)strtoll(
          argv[2],
          NULL,
          10);

  time_t end_time =
      (time_t)strtoll(
          argv[3],
          NULL,
          10);

  std::cerr
      << std::endl
      << "Reading input file..."
      << std::endl;

  t0.start();

  graph<symmetricVertex> G =
      readGraph<symmetricVertex>(
          argv[1],
          false,  // compressed
          true,   // symmetric
          false,  // binary
          false   // mmap
      );

  t0.stop();

  std::cerr
      << std::endl
      << "Building Temporal Graph..."
      << std::endl;

  t1.start();

  TemporalGraphV2 t_graph(G);

  t1.stop();

  std::cerr << std::endl;

  std::cerr
      << "num_vertices="
      << t_graph.NumVertices()
      << std::endl;

  std::cerr
      << "num_edges="
      << t_graph.NumEdges()
      << std::endl;

  std::cerr
      << "start_time="
      << start_time
      << std::endl;

  std::cerr
      << "end_time="
      << end_time
      << std::endl;

  std::cerr
      << "timing:"
      << std::endl;

  t0.reportTotal(
      "creation_time-ligra_csr");

  t1.reportTotal(
      "creation_time-tgraph");

  std::cerr << std::endl;

  Compute(
      t_graph,
      G,
      start_time,
      end_time);

  int num_rounds = 3;

  std::cerr
      << "Running "
      << num_rounds
      << " rounds of TemporalKCoreHB..."
      << std::endl;

  for (int i = 0;
       i < num_rounds;
       ++i) {

    startTime();

    Compute(
        t_graph,
        G,
        start_time,
        end_time);

    nextTime("runtime");
  }


  G.del();

  return 0;
}
int main(int argc, char* argv[]) {
    return parallel_main(argc, argv);
}