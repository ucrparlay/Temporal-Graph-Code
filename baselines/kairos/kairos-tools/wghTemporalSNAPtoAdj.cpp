#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

class FastInput {
 public:
  explicit FastInput(const std::string& path) : f_(std::fopen(path.c_str(), "rb")) {
    if (!f_) throw std::runtime_error("cannot open input: " + path);
  }
  ~FastInput() { if (f_) std::fclose(f_); }

  bool next_u64(uint64_t& out) {
    int c;
    do {
      c = getc_fast();
      if (c == EOF) return false;
    } while (c <= ' ');

    bool neg = false;
    if (c == '-') { neg = true; c = getc_fast(); }
    uint64_t v = 0;
    while (c > ' ') {
      if (c < '0' || c > '9') throw std::runtime_error("non-integer token in input");
      v = v * 10 + static_cast<unsigned>(c - '0');
      c = getc_fast();
    }
    if (neg) throw std::runtime_error("negative value where unsigned integer expected");
    out = v;
    return true;
  }

 private:
  static constexpr size_t kBufSize = 1u << 20;
  FILE* f_ = nullptr;
  char buf_[kBufSize];
  size_t pos_ = 0, len_ = 0;

  int getc_fast() {
    if (pos_ == len_) {
      len_ = std::fread(buf_, 1, kBufSize, f_);
      pos_ = 0;
      if (len_ == 0) return EOF;
    }
    return static_cast<unsigned char>(buf_[pos_++]);
  }
};

struct Arrays {
  std::vector<uint64_t> offsets;   // n+1 internally
  std::vector<uint32_t> dst;
  std::vector<uint64_t> weight;
  std::vector<uint64_t> start;
  std::vector<uint64_t> end;
};

static void usage(const char* argv0) {
  std::cerr << "Usage: " << argv0 << " [-s] INPUT.snap OUTPUT.ligra\n"
            << "Input rows: source destination weight start_time end_time\n"
            << "-s: add the reverse of every edge (symmetric graph)\n";
}

int main(int argc, char** argv) {
  bool symmetric = false;
  int arg = 1;
  if (arg < argc && std::string(argv[arg]) == "-s") {
    symmetric = true;
    ++arg;
  }
  if (argc - arg != 2) {
    usage(argv[0]);
    return 2;
  }
  const std::string input = argv[arg];
  const std::string output = argv[arg + 1];

  try {
    uint64_t raw_m = 0, max_vertex = 0;
    {
      FastInput in(input);
      uint64_t u, v, w, ts, te;
      while (in.next_u64(u)) {
        if (!in.next_u64(v) || !in.next_u64(w) || !in.next_u64(ts) || !in.next_u64(te))
          throw std::runtime_error("truncated row in input");
        max_vertex = std::max(max_vertex, std::max(u, v));
        ++raw_m;
      }
    }

    if (max_vertex >= std::numeric_limits<uint32_t>::max())
      throw std::runtime_error("vertex id exceeds uint32_t range");
    const uint64_t n64 = max_vertex + 1;  // preserve original IDs, including unused id 0
    const uint64_t m64 = symmetric ? raw_m * 2 : raw_m;
    if (n64 > std::numeric_limits<size_t>::max() || m64 > std::numeric_limits<size_t>::max())
      throw std::runtime_error("graph is too large for this machine");
    const size_t n = static_cast<size_t>(n64);
    const size_t m = static_cast<size_t>(m64);

    std::cerr << "Pass 1 complete: n=" << n64 << " raw_m=" << raw_m
              << " output_m=" << m64 << " symmetric=" << symmetric << "\n";

    Arrays a;
    a.offsets.assign(n + 1, 0);

    // Pass 2: count outgoing degrees.
    {
      FastInput in(input);
      uint64_t u, v, w, ts, te;
      while (in.next_u64(u)) {
        in.next_u64(v); in.next_u64(w); in.next_u64(ts); in.next_u64(te);
        ++a.offsets[static_cast<size_t>(u) + 1];
        if (symmetric) ++a.offsets[static_cast<size_t>(v) + 1];
      }
    }
    for (size_t i = 1; i <= n; ++i) a.offsets[i] += a.offsets[i - 1];
    if (a.offsets[n] != m64) throw std::runtime_error("edge count mismatch after degree scan");

    a.dst.resize(m);
    a.weight.resize(m);
    a.start.resize(m);
    a.end.resize(m);
    std::vector<uint64_t> cursor(a.offsets.begin(), a.offsets.end() - 1);

    // Pass 3: fill CSR arrays.
    {
      FastInput in(input);
      uint64_t u, v, w, ts, te;
      while (in.next_u64(u)) {
        in.next_u64(v); in.next_u64(w); in.next_u64(ts); in.next_u64(te);
        auto put = [&](uint64_t src, uint64_t dest) {
          const uint64_t p = cursor[static_cast<size_t>(src)]++;
          a.dst[static_cast<size_t>(p)] = static_cast<uint32_t>(dest);
          a.weight[static_cast<size_t>(p)] = w;
          a.start[static_cast<size_t>(p)] = ts;
          a.end[static_cast<size_t>(p)] = te;
        };
        put(u, v);
        if (symmetric) put(v, u);
      }
    }

    std::ofstream out(output, std::ios::binary);
    if (!out) throw std::runtime_error("cannot open output: " + output);
    out.rdbuf()->pubsetbuf(nullptr, 1 << 20);
    out << "WeightedTemporalAdjacencyGraph\n" << n64 << '\n' << m64 << '\n';
    // Ligra text format stores n offsets (not the terminal offset[n]).
    for (size_t i = 0; i < n; ++i) out << a.offsets[i] << '\n';
    for (uint32_t x : a.dst) out << x << '\n';
    for (uint64_t x : a.weight) out << x << '\n';
    for (uint64_t x : a.start) out << x << '\n';
    for (uint64_t x : a.end) out << x << '\n';
    out.close();
    if (!out) throw std::runtime_error("write failed: " + output);

    std::cerr << "Wrote " << output << "\n";
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
  }
  return 0;
}
