
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <tuple>
#include <unistd.h>
#include <utility>
#include <vector>

#include "conn.h"

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

static double seconds(TimePoint a, TimePoint b) {
  return std::chrono::duration<double>(b - a).count();
}

static void require(bool b, const std::string& why) {
  if (!b) throw std::runtime_error(why);
}

// Same buffered integer reader as the AM-tree PC driver.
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
      require(val <= (limit - digit) / 10, "Integer overflows int64_t");
      val = val * 10 + digit;
      c = next_ch();
    }
    require(c == EOF || c == ' ' || c == '\t' ||
                c == '\r' || c == '\n',
            "Invalid character in integer file");
    if (neg && val == (uint64_t{1} << 63))
      out = INT64_MIN;
    else
      out = neg ? -static_cast<int64_t>(val) : static_cast<int64_t>(val);
    return true;
  }
};

struct Edge {
  int u, v;
  int64_t time;
};

struct VertexPair {
  int u, v;
};

struct Predicate {
  int64_t l, r;
};

struct EncodedQuery {
  int u, v, lower_rank, version;
};

static int checked_vertex(int64_t x) {
  require(x >= 0 && x < INT32_MAX,
          "Vertex ID outside [0, INT_MAX)");
  return static_cast<int>(x);
}

static std::vector<Edge> load_graph(const std::string& path, int& n) {
  IntReader in(path);
  std::vector<Edge> edges;
  int max_v = -1;
  int64_t uu, vv, t;

  while (in.read(uu)) {
    require(in.read(vv) && in.read(t),
            "Incomplete graph row (expected: u v time)");
    int u = checked_vertex(uu);
    int v = checked_vertex(vv);
    max_v = std::max({max_v, u, v});
    edges.push_back({u, v, t});
  }

  require(!edges.empty(), "Graph is empty");
  require(max_v <= INT32_MAX - 2,
          "Vertex count would overflow int");
  n = max_v + 1;
  return edges;
}

static std::vector<VertexPair> load_pairs(const std::string& path, int n) {
  std::ifstream in(path);
  require(in.good(), "Cannot open pairs: " + path);

  std::vector<VertexPair> pairs;
  std::string line;
  int lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    auto nonwhite = line.find_first_not_of(" \r\t");
    if (nonwhite == std::string::npos || line[nonwhite] == '#') continue;

    long long u, v;
    std::istringstream ss(line);
    require(static_cast<bool>(ss >> u >> v),
            "Invalid pair at line " + std::to_string(lineno));
    require(u >= 0 && u < n && v >= 0 && v < n,
            "Pair vertex outside graph vertex range");
    require(u != v, "Pairs should have distinct vertices");
    pairs.push_back({static_cast<int>(u), static_cast<int>(v)});
  }
  require(!pairs.empty(), "No vertex pairs loaded");
  return pairs;
}

static std::vector<Predicate> load_predicates(const std::string& path) {
  std::ifstream in(path);
  require(in.good(), "Cannot open predicates: " + path);

  std::vector<Predicate> queries;
  std::string line;
  int lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    auto nonwhite = line.find_first_not_of(" \r\t");
    if (nonwhite == std::string::npos || line[nonwhite] == '#') continue;

    int64_t l, r;
    std::istringstream ss(line);
    require(static_cast<bool>(ss >> l >> r),
            "Expected 'l r' at predicate line " +
                std::to_string(lineno));
    require(l <= r, "Timestamp query l > r");
    queries.push_back({l, r});
  }
  require(!queries.empty(), "No temporal predicates loaded");
  return queries;
}

struct Args {
  std::string graph, predicates, pairs, answers;
  std::string mode = "new";  // 'new' is the POEC-Index historical baseline.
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
      std::cout << "Usage: " << argv[0]
                << " --graph <graph.txt>"
                   " --queries <temporal_query.txt>"
                   " --pairs <pc_pairs.txt>"
                   " [--mode new|baseline]"
                   " [--repeat 30] [--answers path]\n";
      std::exit(0);
    } else {
      throw std::runtime_error("Unknown option: " + opt);
    }
  }
  require(!a.graph.empty() && !a.predicates.empty() && !a.pairs.empty(),
          "--graph, --queries and --pairs are required");
  require(a.repeat >= 1 && a.repeat <= 100000,
          "repeat must be in [1, 100000]");
  require(a.mode == "new" || a.mode == "baseline",
          "mode must be 'new' (POEC-Index) or 'baseline' (PEC-Index)");
  return a;
}

// The original OEC implementation stores all timestamps as signed int.
// Preserve temporal order by compressing input timestamps to [0, K).
struct Coordinates {
  std::vector<int64_t> times;

  void build(const std::vector<Edge>& sorted_edges) {
    times.reserve(std::min<size_t>(sorted_edges.size(), 1000000));
    for (const auto& e : sorted_edges) {
      if (times.empty() || times.back() != e.time)
        times.push_back(e.time);
    }
    require(times.size() <= static_cast<size_t>(INT32_MAX) - 2,
            "Too many distinct timestamps for OEC's int index");
    times.shrink_to_fit();
  }

  int version(int64_t r) const {
    return static_cast<int>(
        std::upper_bound(times.begin(), times.end(), r) - times.begin()) - 1;
  }

  int lower_rank(int64_t l) const {
    return static_cast<int>(
        std::lower_bound(times.begin(), times.end(), l) - times.begin());
  }
};

static std::vector<EncodedQuery> make_queries(
    const std::vector<Predicate>& predicates,
    const std::vector<VertexPair>& pairs,
    const Coordinates& coords) {
  require(predicates.size() <= SIZE_MAX / pairs.size(),
          "Too many queries");
  std::vector<EncodedQuery> queries;
  queries.reserve(predicates.size() * pairs.size());
  for (const auto& p : predicates) {
    int lower = coords.lower_rank(p.l);
    int version = coords.version(p.r);
    for (const auto& pair : pairs)
      queries.push_back({pair.u, pair.v, lower, version});
  }
  return queries;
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

static void execute(SpanCC& index,
                    const std::vector<EncodedQuery>& queries,
                    bool is_new,
                    std::vector<uint8_t>& answers) {
  for (size_t i = 0; i < queries.size(); ++i) {
    const auto& q = queries[i];
    bool connected = (q.u == q.v);
    if (!connected && q.version >= q.lower_rank) {
      connected = is_new
          ? index.query_new(q.u, q.v, q.lower_rank, q.version)
          : index.query(q.u, q.v, q.lower_rank, q.version);
    }
    answers[i] = static_cast<uint8_t>(connected);
  }
}

static QueryResult summarize_answers(const std::vector<uint8_t>& answers) {
  QueryResult result;
  uint64_t checksum = 0x6a09e667f3bcc909ULL;
  for (size_t i = 0; i < answers.size(); ++i) {
    bool connected = answers[i] != 0;
    result.connected += connected;
    checksum = mix(checksum ^ mix(static_cast<uint64_t>(i) * 2 + connected));
  }
  result.checksum = checksum;
  return result;
}

static double gib(double bytes) {
  return bytes / (1024.0 * 1024.0 * 1024.0);
}

static double current_rss_gib() {
  std::ifstream f("/proc/self/statm");
  long long total_pages = 0, rss_pages = 0;
  if (!(f >> total_pages >> rss_pages)) return -1.0;
  long page_size = sysconf(_SC_PAGESIZE);
  if (page_size <= 0) return -1.0;
  return gib(static_cast<double>(rss_pages) * page_size);
}

static double peak_rss_gib() {
  struct rusage ru {};
  if (getrusage(RUSAGE_SELF, &ru) != 0) return -1.0;
#if defined(__APPLE__)
  return gib(static_cast<double>(ru.ru_maxrss));
#else
  return gib(static_cast<double>(ru.ru_maxrss) * 1024.0);
#endif
}

// Estimate the allocated payload and vector storage, not malloc metadata or
// fragmentation. Independent from the RSS-delta number below.
static double estimated_index_gib(const SpanCC& s,
                                  uint64_t& index_records) {
  double bytes = sizeof(SpanCC);
  bytes += static_cast<double>(s.p.capacity()) * sizeof(int);
  bytes += static_cast<double>(s.t.capacity()) * sizeof(int);
  bytes += static_cast<double>(s.f.capacity()) * sizeof(int);
  bytes += static_cast<double>(s.check.capacity()) / 8.0;
  bytes += static_cast<double>(s.idx.capacity()) * sizeof(std::vector<IEdge>);
  index_records = 0;
  for (const auto& history : s.idx) {
    bytes += static_cast<double>(history.capacity()) * sizeof(IEdge);
    index_records += static_cast<uint64_t>(history.size());
  }
  return gib(bytes);
}

static void run(const Args& args,
                std::vector<Edge>& edges,
                int n,
                const std::vector<Predicate>& predicates,
                const std::vector<VertexPair>& pairs) {
  const bool is_new = (args.mode == "new");
  const double rss_before_build = current_rss_gib();
  const auto build_t0 = Clock::now();

  const auto by_time = [](const Edge& a, const Edge& b) {
    return a.time < b.time;
  };
  if (!std::is_sorted(edges.begin(), edges.end(), by_time)) {
    std::sort(edges.begin(), edges.end(),
              [](const Edge& a, const Edge& b) {
                return std::tie(a.time, a.u, a.v) <
                       std::tie(b.time, b.u, b.v);
              });
  }
  const auto sort_t1 = Clock::now();

  Coordinates coords;
  coords.build(edges);
  // Replace original timestamps with monotone ranks. This also allows
  // datasets whose original timestamps exceed signed 32-bit int.
  int rank = -1;
  int64_t previous_time = 0;
  for (auto& e : edges) {
    if (rank < 0 || e.time != previous_time) {
      ++rank;
      previous_time = e.time;
    }
    e.time = rank;
  }
  const auto coord_t1 = Clock::now();

  require(edges.size() <= static_cast<size_t>(LLONG_MAX),
          "Too many edges for OEC metadata");
  SpanCC index("");  // No graph.stream or index files are created.
  index.n = n;
  index.m = static_cast<long long>(edges.size());
  index.is_streaming = false;
  index.p.assign(static_cast<size_t>(n), -1);
  index.t.assign(static_cast<size_t>(n), -1);
  index.idx.resize(static_cast<size_t>(n));
  // Match the original code's deterministic rand()-based order.
  std::srand(1);
  index.create_order(is_new);
  const auto init_t1 = Clock::now();

  for (const auto& e : edges) {
    // A self-loop never affects connectivity; PEC-Index assumes u != v.
    if (e.u == e.v) continue;
    const int t = static_cast<int>(e.time);
    if (is_new)
      index.insert_edge_new(index.f[e.u], index.f[e.v], t, t);
    else
      index.insert_edge(e.u, e.v, t);
  }
  const auto build_t1 = Clock::now();

  const double rss_after_build = current_rss_gib();
  const double index_rss_delta =
      rss_before_build >= 0 && rss_after_build >= 0
          ? rss_after_build - rss_before_build : -1.0;
  const double input_edges_alloc_gib =
      gib(static_cast<double>(edges.capacity()) * sizeof(Edge));
  uint64_t index_records = 0;
  const double index_est = estimated_index_gib(index, index_records);

  const auto encode_t0 = Clock::now();
  auto queries = make_queries(predicates, pairs, coords);
  const auto encode_t1 = Clock::now();
  require(queries.size() == predicates.size() * pairs.size(),
          "Query count mismatch");

  std::vector<uint8_t> answers(queries.size());
  std::vector<double> observed;
  observed.reserve(static_cast<size_t>(args.repeat));
  QueryResult reference;
  const auto all_query_t0 = Clock::now();

  for (int rep = 0; rep < args.repeat; ++rep) {
    const auto q0 = Clock::now();
    execute(index, queries, is_new, answers);
    const auto q1 = Clock::now();
    observed.push_back(seconds(q0, q1));
    // As in the AM-tree driver, checksum computation is outside timing.
    const QueryResult got = summarize_answers(answers);
    if (rep == 0) {
      reference = got;
    } else {
      require(got.checksum == reference.checksum &&
                  got.connected == reference.connected,
              "Checksum changed between query repetitions");
    }
  }
  const auto all_query_t1 = Clock::now();
  const double rss_after_queries = current_rss_gib();

  if (!args.answers.empty()) {
    std::ofstream out(args.answers);
    require(out.good(), "Cannot write answer file: " + args.answers);
    for (uint8_t a : answers)
      out << static_cast<unsigned>(a) << '\n';
    require(out.good(), "Writing answer file failed");
  }

  auto sorted_times = observed;
  std::sort(sorted_times.begin(), sorted_times.end());
  double median = (sorted_times.size() & 1)
      ? sorted_times[sorted_times.size() / 2]
      : 0.5 * (sorted_times[sorted_times.size() / 2 - 1] +
               sorted_times[sorted_times.size() / 2]);
  double sum = 0.0;
  for (double t : observed) sum += t;

  const double encode_s = seconds(encode_t0, encode_t1);
  const double query_avg_s = sum / observed.size();
  std::cout << std::fixed << std::setprecision(9)
            << "model=timestamp\n"
            << "method=" << (is_new ? "poec-index" : "pec-index") << '\n'
            << "mode=" << args.mode << '\n'
            << "num_vertices=" << n << '\n'
            << "num_edges=" << edges.size() << '\n'
            << "num_distinct_timestamps=" << coords.times.size() << '\n'
            << "num_predicates=" << predicates.size() << '\n'
            << "num_pairs=" << pairs.size() << '\n'
            << "num_queries=" << queries.size() << '\n'
            << "time_encoding=rank\n"
            << "build_s=" << seconds(build_t0, build_t1) << '\n'
            << "sort_s=" << seconds(build_t0, sort_t1) << '\n'
            << "coordinates_s=" << seconds(sort_t1, coord_t1) << '\n'
            << "initialize_s=" << seconds(coord_t1, init_t1) << '\n'
            << "insert_s=" << seconds(init_t1, build_t1) << '\n'
            << "query_repeats=" << args.repeat << '\n'
            << "query_first_s=" << observed.front() << '\n'
            << "query_median_s=" << median << '\n'
            << "query_avg_s=" << query_avg_s << '\n'
            << "query_repeats_wall_s=" << seconds(all_query_t0, all_query_t1) << '\n'
            << "query_encode_s=" << encode_s << '\n'
            << "query_total_first_s=" << observed.front() + encode_s << '\n'
            << "query_total_median_s=" << median + encode_s << '\n'
            << "rss_before_build_gib=" << rss_before_build << '\n'
            << "rss_after_build_gib=" << rss_after_build << '\n'
            << "index_gib_rss_delta=" << index_rss_delta << '\n'
            << "index_gib_estimated_capacity=" << index_est << '\n'
            << "index_history_records=" << index_records << '\n'
            << "input_edges_alloc_gib=" << input_edges_alloc_gib << '\n'
            << "rss_after_queries_gib=" << rss_after_queries << '\n'
            << "peak_rss_gib=" << peak_rss_gib() << '\n'
            << "connected_count=" << reference.connected << '\n'
            << "checksum=" << reference.checksum << '\n';
}

int main(int argc, char** argv) {
  try {
    Args args = parse_args(argc, argv);
    int n = 0;
    const auto io0 = Clock::now();
    auto edges = load_graph(args.graph, n);
    auto predicates = load_predicates(args.predicates);
    auto pairs = load_pairs(args.pairs, n);
    const auto io1 = Clock::now();

    std::cerr << "[OEC PC] input loaded: n=" << n
              << " m=" << edges.size()
              << " predicates=" << predicates.size()
              << " pairs=" << pairs.size()
              << " io_s=" << std::fixed << std::setprecision(6)
              << seconds(io0, io1) << '\n';
    run(args, edges, n, predicates, pairs);
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "[Error] " << ex.what() << '\n';
    return 1;
  }
}
