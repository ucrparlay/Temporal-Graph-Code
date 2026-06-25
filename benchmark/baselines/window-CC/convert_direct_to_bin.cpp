#include <random>
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

enum class DataType : uint8_t {
  NONE = 0,
  UINT8 = 10,
  UINT16 = 11,
  UINT32 = 12,
  UINT64 = 13,
  INT8 = 20,
  INT16 = 21,
  INT32 = 22,
  INT64 = 23,
  FLOAT32 = 30,
  FLOAT64 = 31
};

struct Edge {
  uint32_t u;
  uint32_t v;
  int64_t raw_t;
};

struct OutEdge {
  uint32_t u;
  uint32_t v;
  uint32_t t;
};

static uint32_t get_id(
    uint64_t x,
    std::unordered_map<uint64_t, uint32_t>& mp) {
  auto it = mp.find(x);
  if (it != mp.end()) return it->second;
  uint32_t id = static_cast<uint32_t>(mp.size());
  mp.emplace(x, id);
  return id;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "Usage: " << argv[0]
              << " out.wikipedia-growth wk_signal.bin [query.txt]\n";
    return 1;
  }

  std::string input = argv[1];
  std::string output = argv[2];
  std::string query_output = argc >= 4 ? argv[3] : "query.txt";

  std::ifstream fin(input);
  if (!fin) {
    std::cerr << "Cannot open input: " << input << "\n";
    return 1;
  }

  std::unordered_map<uint64_t, uint32_t> idmap;
  idmap.reserve(4'000'000);

  std::vector<Edge> edges;
  edges.reserve(45'000'000);

  std::string line;
  uint64_t raw_lines = 0;
  uint64_t skipped = 0;
  uint64_t self_loops = 0;

  while (std::getline(fin, line)) {
    if (line.empty()) continue;
    if (line[0] == '%' || line[0] == '#') continue;

    std::istringstream iss(line);
    std::vector<int64_t> cols;
    int64_t x;
    while (iss >> x) cols.push_back(x);

    if (cols.size() < 3) {
      skipped++;
      continue;
    }

    uint64_t raw_u = static_cast<uint64_t>(cols[0]);
    uint64_t raw_v = static_cast<uint64_t>(cols[1]);
    int64_t raw_t = cols.back();

    if (raw_u == raw_v) {
      self_loops++;
      continue;
    }

    uint32_t u = get_id(raw_u, idmap);
    uint32_t v = get_id(raw_v, idmap);

    // undirected canonicalization
    //if (u > v) std::swap(u, v);

    edges.push_back({u, v, raw_t});
    raw_lines++;
  }

  std::cerr << "Loaded temporal edges: " << edges.size() << "\n";
  std::cerr << "Vertices after remap: " << idmap.size() << "\n";
  std::cerr << "Skipped malformed lines: " << skipped << "\n";
  std::cerr << "Dropped self loops: " << self_loops << "\n";

  // Sort by raw timestamp and normalize timestamps to 0,1,2,...
  std::sort(edges.begin(), edges.end(),
            [](const Edge& a, const Edge& b) {
              if (a.raw_t != b.raw_t) return a.raw_t < b.raw_t;
              if (a.u != b.u) return a.u < b.u;
              return a.v < b.v;
            });

  std::vector<OutEdge> out;
  out.reserve(edges.size());

  uint32_t cur_t = 0;
  int64_t last_raw_t = edges.empty() ? 0 : edges[0].raw_t;

  for (size_t i = 0; i < edges.size(); i++) {
    if (i > 0 && edges[i].raw_t != last_raw_t) {
      cur_t++;
      last_raw_t = edges[i].raw_t;
    }
    out.push_back({edges[i].u, edges[i].v, cur_t});
  }

  uint32_t tmax = cur_t;

  // Count unique undirected pairs.
  std::vector<uint64_t> pairs;
  pairs.reserve(out.size());
  for (const auto& e : out) {
    uint64_t key = (static_cast<uint64_t>(e.u) << 32) | e.v;
    pairs.push_back(key);
  }
  std::sort(pairs.begin(), pairs.end());
  uint64_t num_unique_edges =
      std::unique(pairs.begin(), pairs.end()) - pairs.begin();

  uint64_t num_vertices = idmap.size();
  uint64_t total_updates = out.size();

  std::cerr << "tmax normalized: " << tmax << "\n";
  std::cerr << "Unique undirected pairs: " << num_unique_edges << "\n";
  std::cerr << "Total updates: " << total_updates << "\n";

  std::ofstream fout(output, std::ios::binary);
  if (!fout) {
    std::cerr << "Cannot open output: " << output << "\n";
    return 1;
  }

  // Header: exactly 32 bytes.
  fout.write(reinterpret_cast<const char*>(&num_vertices), sizeof(uint64_t));
  fout.write(reinterpret_cast<const char*>(&num_unique_edges), sizeof(uint64_t));
  fout.write(reinterpret_cast<const char*>(&total_updates), sizeof(uint64_t));

  uint8_t signal = 1;
  uint8_t vertex_type = static_cast<uint8_t>(DataType::UINT32);
  uint8_t timestamp_type = static_cast<uint8_t>(DataType::UINT32);
  uint8_t directed = 1;
  uint8_t weight_type = static_cast<uint8_t>(DataType::NONE);

  fout.write(reinterpret_cast<const char*>(&signal), sizeof(uint8_t));
  fout.write(reinterpret_cast<const char*>(&vertex_type), sizeof(uint8_t));
  fout.write(reinterpret_cast<const char*>(&timestamp_type), sizeof(uint8_t));
  fout.write(reinterpret_cast<const char*>(&directed), sizeof(uint8_t));
  fout.write(reinterpret_cast<const char*>(&weight_type), sizeof(uint8_t));

  // Pad to 32 bytes.
  uint8_t pad[3] = {0, 0, 0};
  fout.write(reinterpret_cast<const char*>(pad), 3);

  // Rows: src, dst, timestamp.
  for (const auto& e : out) {
    fout.write(reinterpret_cast<const char*>(&e.u), sizeof(uint32_t));
    fout.write(reinterpret_cast<const char*>(&e.v), sizeof(uint32_t));
    fout.write(reinterpret_cast<const char*>(&e.t), sizeof(uint32_t));
  }

  fout.close();

  // Generate paper-style default queries:
  // 1000 queries, window length = 0.8 * tmax, inclusive [ts, te].
  std::ofstream qout(query_output);
  uint32_t window_len = static_cast<uint32_t>(0.8 * tmax);

  std::mt19937_64 rng(1);
  std::uniform_int_distribution<uint32_t> dist(0, tmax - window_len);

  for (int i = 0; i < 100; i++) {
    uint32_t ts = dist(rng);
    uint32_t te = ts + window_len;
    qout << ts << " " << te << "\n";
  }

  qout.close();

  std::cerr << "Wrote graph: " << output << "\n";
  std::cerr << "Wrote queries: " << query_output << "\n";
  return 0;
}
