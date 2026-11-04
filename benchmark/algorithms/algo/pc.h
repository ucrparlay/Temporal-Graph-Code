#pragma once
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "types.h"
#include "parlay/parallel.h"

namespace pc {

struct Pair {
  uintV u, v;
};

struct Options {
  int warmup_rounds = 1;
  int rounds = 3;
};

struct BatchReport {
  std::vector<uint8_t> answers;  // one answer per pair, in input order
  double query_first_s = 0;
  double query_median_s = 0;
  double query_avg_s = 0;
  double query_min_s = 0;
  double query_total_measured_s = 0;
  uint64_t connected_count = 0;
  uint64_t checksum = 0;
  double extract_s = -1; // static snapshot extraction, excluded from PC query time
  size_t workers = 0;
  int rounds = 0;
};

inline void Check(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error("[pc] " + message);
}

// Compatible with AM-tree's pc_pairs.txt: one 'u v' per line, no header.
inline std::vector<Pair> LoadPairs(const std::string& filename, size_t n) {
  std::ifstream in(filename);
  Check(static_cast<bool>(in), "Cannot open pairs file: " + filename);
  std::vector<Pair> pairs;
  std::string line;
  size_t line_no = 0;
  while (std::getline(in, line)) {
    ++line_no;
    auto start = line.find_first_not_of(" \t\r");
    if (start == std::string::npos || line[start] == '#') continue;
    std::istringstream ss(line);
    long long u = -1, v = -1;
    Check(static_cast<bool>(ss >> u >> v),
          "Invalid pair at line " + std::to_string(line_no));
    ss >> std::ws;
    Check(ss.eof() || ss.peek() == '#',
          "Unexpected trailing data at line " + std::to_string(line_no));
    Check(u >= 0 && v >= 0 && static_cast<uint64_t>(u) < n &&
              static_cast<uint64_t>(v) < n && u != v,
          "Out-of-range or identical vertices at line " + std::to_string(line_no));
    pairs.push_back({static_cast<uintV>(u), static_cast<uintV>(v)});
  }
  Check(!pairs.empty(), "No pairs in " + filename);
  return pairs;
}

// EXACT same checksum scheme as the supplied AM-tree baseline.
inline uint64_t Mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline uint64_t Checksum(const std::vector<uint8_t>& answers) {
  uint64_t x = 0x6a09e667f3bcc909ULL;
  for (size_t i = 0; i < answers.size(); ++i)
    x = Mix(x ^ Mix(static_cast<uint64_t>(i) * 2 + (answers[i] != 0)));
  return x;
}

inline void WriteAnswers(const std::string& filename,
                         const std::vector<uint8_t>& answers) {
  std::ofstream out(filename);
  Check(static_cast<bool>(out), "Cannot write answers: " + filename);
  for (uint8_t a : answers) out << static_cast<unsigned>(a) << '\n';
  Check(static_cast<bool>(out), "Writing answers failed: " + filename);
}

inline void CheckEqual(const std::vector<uint8_t>& a,
                       const std::vector<uint8_t>& b) {
  Check(a.size() == b.size(), "Answer vector sizes differ");
  for (size_t i = 0; i < a.size(); ++i)
    Check(a[i] == b[i], "Static/temporal PC mismatch at pair index " +
                            std::to_string(i));
}

// A visited bitmap that clears only words touched by the previous query.
// No O(n) clear between BFS queries.
class Workspace {
  size_t num_words_ = 0;
  std::vector<uint64_t> seen_[2];
  std::vector<uint32_t> touched_[2];
  std::vector<uintV> queue_[2];
  size_t head_[2] = {0, 0};
  size_t layer_end_[2] = {0, 0};

 public:
  void Ensure(size_t n) {
    const size_t words = (n + 63) / 64;
    if (words <= num_words_) return;
    seen_[0].resize(words, 0);
    seen_[1].resize(words, 0);
    num_words_ = words;
  }

  void Reset() {
    for (int side = 0; side < 2; ++side) {
      for (uint32_t word : touched_[side]) seen_[side][word] = 0;
      touched_[side].clear();
      queue_[side].clear();
      head_[side] = 0;
      layer_end_[side] = 0;
    }
  }

  bool Seen(int side, uintV v) const {
    return (seen_[side][static_cast<size_t>(v) >> 6] >> (v & 63)) & 1ULL;
  }

  bool Visit(int side, uintV v) {
    const size_t idx = static_cast<size_t>(v) >> 6;
    uint64_t& word = seen_[side][idx];
    const uint64_t mask = uint64_t{1} << (v & 63);
    if ((word & mask) != 0) return false;
    if (word == 0) touched_[side].push_back(static_cast<uint32_t>(idx));
    word |= mask;
    return true;
  }

  template <class ScanNeighbors>
  bool Connected(uintV s, uintV t, size_t n, ScanNeighbors& scan) {
    Check(static_cast<size_t>(s) < n && static_cast<size_t>(t) < n,
          "PC query has invalid vertex ID");
    if (s == t) return true;
    Ensure(n);
    Reset();

    Visit(0, s);
    Visit(1, t);
    queue_[0].push_back(s);
    queue_[1].push_back(t);
    layer_end_[0] = layer_end_[1] = 1;

    while (head_[0] < layer_end_[0] && head_[1] < layer_end_[1]) {
      const size_t f0 = layer_end_[0] - head_[0];
      const size_t f1 = layer_end_[1] - head_[1];
      const int side = (f0 <= f1) ? 0 : 1;
      const int other = 1 - side;
      const size_t end = layer_end_[side];
      bool found = false;

      while (head_[side] < end && !found) {
        const uintV u = queue_[side][head_[side]++];
        scan(u, [&](uintV v) -> bool {
          if (found) return false;  // temporal API may not support break
          Check(static_cast<size_t>(v) < n,
                "Out-of-range neighbor in PC traversal");
          if (Seen(other, v)) {
            found = true;
            return false;
          }
          if (Visit(side, v)) queue_[side].push_back(v);
          return true;
        });
      }
      if (found) return true;
      layer_end_[side] = queue_[side].size();
    }
    return false;
  }
};

class ParallelBatch {
  size_t n_;
  std::vector<Workspace> workspaces_;

 public:
  explicit ParallelBatch(size_t n)
      : n_(n), workspaces_(std::max<size_t>(1, parlay::num_workers())) {}

  size_t workers() const { return workspaces_.size(); }

  template <class ScanNeighbors>
  void Run(const std::vector<Pair>& pairs, ScanNeighbors& scan,
           std::vector<uint8_t>& answers) {
    Check(answers.size() == pairs.size(), "Answer buffer size mismatch");
    parlay::parallel_for(0, pairs.size(), [&](size_t i) {
      const size_t id = static_cast<size_t>(parlay::worker_id());
      // parlay::worker_id() is stable within a non-nested parallel_for.
      Workspace& ws = workspaces_[id];
      answers[i] = static_cast<uint8_t>(
          ws.Connected(pairs[i].u, pairs[i].v, n_, scan));
    }, 1);
  }
};

template <class ScanNeighbors>
BatchReport Benchmark(size_t n, const std::vector<Pair>& pairs,
                      ScanNeighbors scan, Options opt = {}) {
  Check(n != 0, "Cannot run PC on an empty graph");
  Check(!pairs.empty(), "At least one PC pair is required");
  Check(opt.rounds >= 1 && opt.warmup_rounds >= 0,
        "rounds must be >=1 and warmup_rounds must be >=0");
  for (const auto& p : pairs)
    Check(static_cast<size_t>(p.u) < n && static_cast<size_t>(p.v) < n,
          "Pair vertex ID is out of range");

  ParallelBatch batch(n);
  std::vector<uint8_t> answers(pairs.size());

  for (int warm = 0; warm < opt.warmup_rounds; ++warm)
    batch.Run(pairs, scan, answers);

  std::vector<uint8_t> expected;
  std::vector<double> durations;
  durations.reserve(static_cast<size_t>(opt.rounds));
  using Clock = std::chrono::steady_clock;
  for (int r = 0; r < opt.rounds; ++r) {
    auto t0 = Clock::now();
    batch.Run(pairs, scan, answers);
    auto t1 = Clock::now();
    durations.push_back(std::chrono::duration<double>(t1 - t0).count());
    if (r == 0) expected = answers;
    else CheckEqual(expected, answers);
  }

  auto sorted = durations;
  std::sort(sorted.begin(), sorted.end());
  const size_t k = sorted.size() / 2;
  const double median = sorted.size() % 2 == 1
                            ? sorted[k]
                            : (sorted[k - 1] + sorted[k]) / 2;
  BatchReport report;
  report.answers = std::move(answers);
  report.query_first_s = durations.front();
  report.query_median_s = median;
  report.query_min_s = sorted.front();
  report.query_total_measured_s =
      std::accumulate(durations.begin(), durations.end(), 0.0);
  report.query_avg_s = report.query_total_measured_s / opt.rounds;
  report.workers = batch.workers();
  report.rounds = opt.rounds;
  for (uint8_t x : report.answers) report.connected_count += (x != 0);
  report.checksum = Checksum(report.answers);
  return report;
}

inline void PrintReport(const char* model, const char* kind,
                        int32_t start, int32_t end,
                        const BatchReport& report,
                        double extract_s = -1) {
  std::cout << std::fixed << std::setprecision(9)
            << "[pc] graph_type=" << model
            << " mode=" << kind
            << " algorithm=bidirectional_bfs"
            << " parallelism=across_pairs"
            << " workers=" << report.workers
            << " ts_window=[" << start << ',' << end << "]"
            << " num_pairs=" << report.answers.size()
            << " num_queries=" << report.answers.size()
            << " query_repeats=" << report.rounds
            << " query_first_s=" << report.query_first_s
            << " query_median_s=" << report.query_median_s
            << " query_avg_s=" << report.query_avg_s
            << " query_min_s=" << report.query_min_s
            << " query_total_measured_s=" << report.query_total_measured_s
            << " connected_count=" << report.connected_count
            << " checksum=" << report.checksum;
  if (extract_s >= 0) std::cout << " extract_s=" << extract_s;
  std::cout << '\n';
}

}  // namespace pc
