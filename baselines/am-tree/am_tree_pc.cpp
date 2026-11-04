
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <sys/resource.h>
#include <unistd.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "am_tree_lazy.h"
#include "am_tree_strict.h"

#ifndef PERSISTENT
#error "AM-tree historical PC requires -DPERSISTENT"
#endif
#if defined(PC_MODEL_TIMESTAMP) == defined(PC_MODEL_INTERVAL)
#error "Define exactly one of PC_MODEL_TIMESTAMP or PC_MODEL_INTERVAL"
#endif

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

static double seconds(TimePoint a, TimePoint b) {
  return std::chrono::duration<double>(b - a).count();
}

static void require(bool b, const std::string& why) {
  if (!b) throw std::runtime_error(why);
}

// Buffered integer reader.
class IntReader {
  static constexpr size_t CAP = 1 << 20;
  FILE* file_ = nullptr;
  char buf_[CAP];
  size_t pos_ = 0, size_ = 0;

  int next_ch() {
    if (pos_ == size_) {
      size_ = std::fread(buf_, 1, CAP, file_);
      pos_ = 0;
      if (size_ == 0) return EOF;
    }
    return static_cast<unsigned char>(buf_[pos_++]);
  }

 public:
  explicit IntReader(const std::string& path) {
    file_ = std::fopen(path.c_str(), "rb");
    require(file_ != nullptr, "Cannot open: " + path);
  }

  ~IntReader() {
    if (file_) std::fclose(file_);
  }

  IntReader(const IntReader&) = delete;
  IntReader& operator=(const IntReader&) = delete;

  bool read(int64_t& out) {
    int c;
    while (true) {
      c = next_ch();
      if (c == EOF) return false;
      if (c == '#') {
        while ((c = next_ch()) != EOF && c != '\n') {}
        continue;
      }
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
      break;
    }

    bool neg = false;
    if (c == '-' || c == '+') {
      neg = (c == '-');
      c = next_ch();
    }

    require(c >= '0' && c <= '9', "Expected integer in graph file");

    uint64_t val = 0;
    const uint64_t limit =
        neg ? (uint64_t{1} << 63) : uint64_t{INT64_MAX};

    while (c >= '0' && c <= '9') {
      unsigned digit = static_cast<unsigned>(c - '0');
      require(val <= (limit - digit) / 10,
              "Integer overflows int64_t");
      val = val * 10 + digit;
      c = next_ch();
    }

    require(c == EOF || c == ' ' || c == '\t' ||
                c == '\r' || c == '\n',
            "Invalid character in integer file");

    if (neg && val == (uint64_t{1} << 63))
      out = INT64_MIN;
    else
      out = neg ? -static_cast<int64_t>(val)
                : static_cast<int64_t>(val);
    return true;
  }
};

struct Edge {
  int u, v;
  int64_t a, b;
};

struct Pair {
  int u, v;
};

struct Predicate {
  int64_t l, r;
};

struct EncodedQuery {
  int u, v, version, weight_limit;
};

static int checked_vertex(int64_t x) {
  require(x >= 0 && x < INT32_MAX,
          "Vertex ID outside [0, INT_MAX)");
  return static_cast<int>(x);
}

static std::vector<Edge> load_graph(
    const std::string& path, int& n) {
  IntReader in(path);
  std::vector<Edge> edges;
  int max_v = -1;
  int64_t uu, vv, a, b;

  while (in.read(uu)) {
    require(in.read(vv) && in.read(a),
            "Incomplete graph row (u v time)");
#ifdef PC_MODEL_INTERVAL
    require(in.read(b),
            "Incomplete interval row (u v start end)");
    require(a <= b, "Interval start > end");
#else
    b = a;
#endif
    int u = checked_vertex(uu);
    int v = checked_vertex(vv);
    max_v = std::max({max_v, u, v});
    edges.push_back({u, v, a, b});
  }

  require(!edges.empty(), "Graph is empty");
  require(max_v <= INT32_MAX - 2,
          "Vertex count would overflow int");
  n = max_v + 1;
  return edges;
}

static std::vector<Pair> load_pairs(
    const std::string& path, int n) {
  std::ifstream in(path);
  require(in.good(), "Cannot open pairs: " + path);

  std::vector<Pair> pairs;
  std::string line;
  int lineno = 0;

  while (std::getline(in, line)) {
    ++lineno;
    auto nonwhite = line.find_first_not_of(" \r\t");
    if (nonwhite == std::string::npos ||
        line[nonwhite] == '#')
      continue;

    long long u, v;
    std::istringstream ss(line);
    require(static_cast<bool>(ss >> u >> v),
            "Invalid pair at line " +
                std::to_string(lineno));
    require(u >= 0 && u < n && v >= 0 && v < n,
            "Pair vertex outside graph vertex range");
    require(u != v, "Pairs should have distinct vertices");
    pairs.push_back({
        static_cast<int>(u),
        static_cast<int>(v)
    });
  }

  require(!pairs.empty(), "No vertex pairs loaded");
  return pairs;
}

static std::vector<Predicate> load_predicates(
    const std::string& path) {
  std::ifstream in(path);
  require(in.good(), "Cannot open predicates: " + path);

  std::vector<Predicate> queries;
  std::string line;
  int lineno = 0;

  while (std::getline(in, line)) {
    ++lineno;
    auto nonwhite = line.find_first_not_of(" \r\t");
    if (nonwhite == std::string::npos ||
        line[nonwhite] == '#')
      continue;

    std::istringstream ss(line);
    int64_t l, r;
    require(static_cast<bool>(ss >> l),
            "Invalid predicate line " +
                std::to_string(lineno));
#ifdef PC_MODEL_TIMESTAMP
    require(static_cast<bool>(ss >> r),
            "Expected 'l r' in timestamp query file");
    require(l <= r, "Timestamp query l > r");
#else
    r = l;
#endif
    queries.push_back({l, r});
  }

  require(!queries.empty(), "No temporal predicates loaded");
  return queries;
}

struct Args {
  std::string graph, predicates, pairs, answers;
#ifdef PC_MODEL_INTERVAL
  std::string mode = "lazy-perch";
#else
  std::string mode = "lazy-stitch";
#endif
  int repeat = 30;
};

static Args parse_args(int argc, char** argv) {
  Args a;

  for (int i = 1; i < argc; ++i) {
    auto next = [&]() -> std::string {
      require(i + 1 < argc,
              std::string("Missing argument for ") + argv[i]);
      return argv[++i];
    };

    std::string opt = argv[i];

    if (opt == "--graph")
      a.graph = next();
    else if (opt == "--queries")
      a.predicates = next();
    else if (opt == "--pairs")
      a.pairs = next();
    else if (opt == "--mode")
      a.mode = next();
    else if (opt == "--answers")
      a.answers = next();
    else if (opt == "--repeat")
      a.repeat = std::stoi(next());
    else if (opt == "--help" || opt == "-h") {
      std::cout
          << "Usage: " << argv[0]
          << " --graph <graph.txt>"
          << " --queries <temporal_query.txt>"
          << " --pairs <pc_pairs.txt>"
          << " [--mode lazy-stitch|strict-stitch|"
             "lazy-perch|strict-perch]"
          << " [--repeat 30] [--answers path]\n";
      std::exit(0);
    } else {
      throw std::runtime_error("Unknown option: " + opt);
    }
  }

  require(!a.graph.empty() &&
              !a.predicates.empty() &&
              !a.pairs.empty(),
          "--graph, --queries and --pairs are required");
  require(a.repeat >= 1 && a.repeat <= 100000,
          "repeat must be in [1, 100000]");
  return a;
}

// Rank-based coordinate encoding.
struct Coordinates {
  std::vector<int64_t> starts;
#ifdef PC_MODEL_INTERVAL
  std::vector<int64_t> ends;
#endif

  static void unique(std::vector<int64_t>& xs) {
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    require(xs.size() <=
                static_cast<size_t>(INT32_MAX) - 2,
            "Too many distinct timestamps");
    // Release capacity left by deduplication.
    xs.shrink_to_fit();
  }

  void build(const std::vector<Edge>& edges) {
    starts.reserve(
        std::min<size_t>(edges.size(), 1'000'000));

    for (const auto& e : edges) {
      if (starts.empty() || starts.back() != e.a)
        starts.push_back(e.a);
    }

#ifdef PC_MODEL_INTERVAL
    ends.reserve(edges.size());
    for (const auto& e : edges)
      ends.push_back(e.b);
    unique(ends);
#endif

    require(starts.size() <=
                static_cast<size_t>(INT32_MAX) - 2,
            "Too many distinct start times");
    starts.shrink_to_fit();
  }

  int version(int64_t r) const {
    return static_cast<int>(
        std::upper_bound(starts.begin(), starts.end(), r)
            - starts.begin()) - 1;
  }

  int weight_limit(int64_t l) const {
#ifdef PC_MODEL_INTERVAL
    const auto& xs = ends;
#else
    const auto& xs = starts;
#endif
    int rank = static_cast<int>(
        std::lower_bound(xs.begin(), xs.end(), l)
            - xs.begin());
    return -(rank + 2);
  }

  int edge_weight(int64_t b) const {
#ifdef PC_MODEL_INTERVAL
    const auto& xs = ends;
#else
    const auto& xs = starts;
#endif
    auto it = std::lower_bound(xs.begin(), xs.end(), b);
    require(it != xs.end() && *it == b,
            "Internal error: missing endpoint rank");
    return -(static_cast<int>(it - xs.begin()) + 2);
  }
};

static std::vector<EncodedQuery> make_queries(
    const std::vector<Predicate>& predicates,
    const std::vector<Pair>& pairs,
    const Coordinates& co) {

  std::vector<EncodedQuery> result;
  require(predicates.size() <= SIZE_MAX / pairs.size(),
          "Too many queries");
  result.reserve(predicates.size() * pairs.size());

  for (const auto& p : predicates) {
    int version = co.version(p.r);
    int weight_limit = co.weight_limit(p.l);

    for (const auto& pair : pairs) {
      result.push_back({
          pair.u, pair.v, version, weight_limit
      });
    }
  }
  return result;
}

static uint64_t mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

struct QueryResult {
  uint64_t checksum = 0;
  uint64_t connected = 0;
};

template<class Tree>
static void execute(
    Tree& tree,
    const std::vector<EncodedQuery>& qs,
    std::vector<uint8_t>& answers) {

  for (size_t i = 0; i < qs.size(); ++i) {
    const auto& q = qs[i];
    bool connected = (q.u == q.v);

    if (!connected && q.version >= 0) {
      auto w = tree.PathMax(q.u, q.v, q.version);
      connected = w.has_value() &&
                  (*w <= q.weight_limit);
    }

    answers[i] = static_cast<uint8_t>(connected);
  }
}

static QueryResult summarize_answers(
    const std::vector<uint8_t>& answers) {
  QueryResult res;
  uint64_t checksum = 0x6a09e667f3bcc909ULL;

  for (size_t i = 0; i < answers.size(); ++i) {
    bool connected = answers[i] != 0;
    res.connected += connected;
    checksum = mix(
        checksum ^ mix(
            static_cast<uint64_t>(i) * 2 + connected));
  }

  res.checksum = checksum;
  return res;
}

// Current RSS (not peak RSS).
static double current_rss_gib() {
  std::ifstream f("/proc/self/statm");
  long long total_pages = 0, rss_pages = 0;
  if (!(f >> total_pages >> rss_pages))
    return -1.0;

  long page_size = sysconf(_SC_PAGESIZE);
  if (page_size <= 0) return -1.0;

  return static_cast<double>(rss_pages) *
         static_cast<double>(page_size) /
         (1024.0 * 1024.0 * 1024.0);
}

static double peak_rss_gib() {
  struct rusage ru {};
  if (getrusage(RUSAGE_SELF, &ru) != 0)
    return -1.0;

#if defined(__APPLE__)
  return static_cast<double>(ru.ru_maxrss) /
         (1024.0 * 1024.0 * 1024.0);
#else
  return static_cast<double>(ru.ru_maxrss) /
         (1024.0 * 1024.0);
#endif
}

template<class Tree>
static void run(
    const Args& args,
    std::vector<Edge>& edges,
    int n,
    const std::vector<Predicate>& predicates,
    const std::vector<Pair>& pairs) {

  // RSS after graph input, before building the index.
  const double rss_before_build = current_rss_gib();

  auto build_t0 = Clock::now();

  const auto by_start = [](const Edge& x, const Edge& y) {
    return x.a < y.a;
  };

  if (!std::is_sorted(
          edges.begin(), edges.end(), by_start)) {
    std::sort(
        edges.begin(), edges.end(),
        [](const Edge& x, const Edge& y) {
          return std::tie(x.a, x.u, x.v, x.b) <
                 std::tie(y.a, y.u, y.v, y.b);
        });
  }

  auto sort_t1 = Clock::now();

  Coordinates coords;
  coords.build(edges);

  // Transform graph records in-place:
  // a = rank(start)
  // b = -(rank(end) + 2)
  size_t r = 0;
  int64_t previous_start = edges.front().a;

  for (auto& e : edges) {
    if (e.a != previous_start) {
      ++r;
      previous_start = e.a;
    }

#ifdef PC_MODEL_INTERVAL
    int w = coords.edge_weight(e.b);
#else
    int w = -(static_cast<int>(r) + 2);
#endif

    e.a = static_cast<int64_t>(r);
    e.b = static_cast<int64_t>(w);
  }

  auto coord_t1 = Clock::now();

  Tree tree(n);
  auto init_t1 = Clock::now();

  for (const auto& e : edges) {
    tree.Insert(
        e.u, e.v,
        static_cast<int>(e.b),
        static_cast<int>(e.a));
  }

  auto build_t1 = Clock::now();

  // Measure resident memory immediately after construction.
  const double rss_after_build = current_rss_gib();
  const double index_rss_delta =
      (rss_before_build >= 0 && rss_after_build >= 0)
          ? rss_after_build - rss_before_build
          : -1.0;

  // Input edge vector allocation, reported separately.
  const double input_edges_alloc_gib =
      static_cast<double>(edges.capacity()) *
      sizeof(Edge) /
      (1024.0 * 1024.0 * 1024.0);

  // Query coordinate translation.
  auto encode_t0 = Clock::now();
  auto queries = make_queries(predicates, pairs, coords);
  auto encode_t1 = Clock::now();

  require(queries.size() ==
              predicates.size() * pairs.size(),
          "Query count mismatch");

  std::vector<double> observed;
  observed.reserve(static_cast<size_t>(args.repeat));

  std::vector<uint8_t> answers(queries.size());
  QueryResult reference;

  auto all_query_t0 = Clock::now();

  for (int rep = 0; rep < args.repeat; ++rep) {
    auto q0 = Clock::now();
    execute(tree, queries, answers);
    auto q1 = Clock::now();

    observed.push_back(seconds(q0, q1));

    // Checksum calculation excluded from timed queries.
    QueryResult got = summarize_answers(answers);

    if (rep == 0) {
      reference = got;
    } else {
      require(
          got.checksum == reference.checksum &&
          got.connected == reference.connected,
          "Checksum changed between query repetitions");
    }
  }

  auto all_query_t1 = Clock::now();

  const double rss_after_queries = current_rss_gib();

  if (!args.answers.empty()) {
    std::ofstream output(args.answers);
    require(output.good(),
            "Cannot write answer file: " + args.answers);

    for (auto answer : answers)
      output << static_cast<unsigned>(answer) << '\n';

    require(output.good(),
            "Writing answer file failed");
  }

  auto sorted_times = observed;
  std::sort(sorted_times.begin(), sorted_times.end());

  double median =
      (sorted_times.size() & 1)
          ? sorted_times[sorted_times.size() / 2]
          : 0.5 * (
              sorted_times[sorted_times.size() / 2 - 1] +
              sorted_times[sorted_times.size() / 2]);

  double sum = 0;
  for (double v : observed) sum += v;

  const double encode_s = seconds(encode_t0, encode_t1);
  const double query_avg = sum / observed.size();

  std::cout << std::fixed << std::setprecision(9);

#ifdef PC_MODEL_TIMESTAMP
  std::cout << "model=timestamp\n";
#else
  std::cout << "model=interval\n";
#endif

  std::cout
      << "method=" << args.mode << '\n'
      << "num_vertices=" << n << '\n'
      << "num_edges=" << edges.size() << '\n'
      << "num_predicates=" << predicates.size() << '\n'
      << "num_pairs=" << pairs.size() << '\n'
      << "num_queries=" << queries.size() << '\n'
      << "time_encoding=rank\n"

      << "build_s="
      << seconds(build_t0, build_t1) << '\n'
      << "sort_s="
      << seconds(build_t0, sort_t1) << '\n'
      << "coordinates_s="
      << seconds(sort_t1, coord_t1) << '\n'
      << "initialize_s="
      << seconds(coord_t1, init_t1) << '\n'
      << "insert_s="
      << seconds(init_t1, build_t1) << '\n'

      << "query_repeats=" << args.repeat << '\n'
      << "query_first_s=" << observed.front() << '\n'
      << "query_median_s=" << median << '\n'
      << "query_avg_s=" << query_avg << '\n'
      << "query_repeats_wall_s="
      << seconds(all_query_t0, all_query_t1) << '\n'
      << "query_encode_s=" << encode_s << '\n'
      << "query_total_first_s="
      << observed.front() + encode_s << '\n'
      << "query_total_median_s="
      << median + encode_s << '\n'

      << "rss_before_build_gib="
      << rss_before_build << '\n'
      << "rss_after_build_gib="
      << rss_after_build << '\n'
      << "index_gib_rss_delta="
      << index_rss_delta << '\n'
      << "input_edges_alloc_gib="
      << input_edges_alloc_gib << '\n'
      << "rss_after_queries_gib="
      << rss_after_queries << '\n'
      << "peak_rss_gib="
      << peak_rss_gib() << '\n'

      << "connected_count="
      << reference.connected << '\n'
      << "checksum="
      << reference.checksum << '\n';
}

int main(int argc, char** argv) {
  try {
    auto args = parse_args(argc, argv);

    int n = 0;
    auto io0 = Clock::now();

    auto edges = load_graph(args.graph, n);
    auto predicates = load_predicates(args.predicates);
    auto pairs = load_pairs(args.pairs, n);

    auto io1 = Clock::now();

    std::cerr
        << "[AM-tree PC] input loaded: n=" << n
        << " m=" << edges.size()
        << " predicates=" << predicates.size()
        << " pairs=" << pairs.size()
        << " io_s=" << std::fixed
        << std::setprecision(6)
        << seconds(io0, io1) << '\n';

    if (args.mode == "lazy-stitch") {
      run<AMTreeLazy<AMTreeMode::Stitch>>(
          args, edges, n, predicates, pairs);
    } else if (args.mode == "strict-stitch") {
      run<AMTreeStrict<AMTreeMode::Stitch>>(
          args, edges, n, predicates, pairs);
    } else if (args.mode == "lazy-perch") {
      run<AMTreeLazy<AMTreeMode::Perch>>(
          args, edges, n, predicates, pairs);
    } else if (args.mode == "strict-perch") {
      run<AMTreeStrict<AMTreeMode::Perch>>(
          args, edges, n, predicates, pairs);
    } else {
      throw std::runtime_error(
          "Invalid AM-tree mode: " + args.mode);
    }

    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "[Error] " << ex.what() << '\n';
    return 1;
  }
}