#pragma once

#include <atomic>
#include <cstdint>
#include <iostream>
#include <chrono>

using Clock = std::chrono::steady_clock;

inline double SecondsSince(Clock::time_point t0, Clock::time_point t1) {
  return std::chrono::duration<double>(t1 - t0).count();
}

struct TemporalBFSProfile {
  // Time.
  inline static double to_sparse_time = 0.0;
  inline static double to_dense_time = 0.0;

  inline static double degree_time = 0.0;

  inline static double sparse_edge_map_time = 0.0;
  inline static double dense_edge_map_time = 0.0;

  inline static double from_dense_time = 0.0;

  // Counts.
  inline static uint64_t sparse_rounds = 0;
  inline static uint64_t dense_rounds = 0;

  inline static uint64_t to_sparse_calls = 0;
  inline static uint64_t to_dense_calls = 0;
  inline static uint64_t from_dense_calls = 0;
  inline static double dense_init_time=0.0;
  inline static double dense_traversal_time=0.0;
  inline static double dense_frontier_scan_time=0.0;

  static void Reset() {
    to_sparse_time = 0.0;
    to_dense_time = 0.0;
    degree_time = 0.0;
    sparse_edge_map_time = 0.0;
    dense_edge_map_time = 0.0;
    from_dense_time = 0.0;

    sparse_rounds = 0;
    dense_rounds = 0;

    to_sparse_calls = 0;
    to_dense_calls = 0;
    from_dense_calls = 0;
    dense_init_time=0.0;
    dense_traversal_time=0.0;
  }

  static void Print() {
    std::cout
        << "[temporal_bfs_profile]\n"
        << "to_sparse_time=" << to_sparse_time << "\n"
        << "to_dense_time=" << to_dense_time << "\n"
        << "degree_time=" << degree_time << "\n"
        << "sparse_edge_map_time=" << sparse_edge_map_time << "\n"
        << "dense_edge_map_time=" << dense_edge_map_time << "\n"
        << "from_dense_time=" << from_dense_time << "\n"
        << "dense_init_time=" << dense_init_time << "\n"
        << "dense_traversal_time=" << dense_traversal_time << "\n"
        << "dense_frontier_scan_time=" << dense_frontier_scan_time << "\n"
        << "sparse_rounds=" << sparse_rounds << "\n"
        << "dense_rounds=" << dense_rounds << "\n"
        << "to_sparse_calls=" << to_sparse_calls << "\n"
        << "to_dense_calls=" << to_dense_calls << "\n"
        << "from_dense_calls=" << from_dense_calls
        << std::endl;
  }
};