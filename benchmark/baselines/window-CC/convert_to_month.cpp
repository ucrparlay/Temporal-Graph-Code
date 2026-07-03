#include <sstream>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

struct Edge {
  uint64_t u;
  uint64_t v;
  int64_t t;
};

int main(int argc, char** argv) {
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  if (argc != 3) {
    std::cerr << "Usage: " << argv[0] << " input.txt output.txt\n";
    return 1;
  }

  const std::string input_path = argv[1];
  const std::string output_path = argv[2];

  std::ifstream fin(input_path);
  if (!fin) {
    std::cerr << "Cannot open input file: " << input_path << "\n";
    return 1;
  }

  std::vector<Edge> edges;
  edges.reserve(10000000);

  uint64_t u, v;
  int64_t t;
  int64_t min_t = std::numeric_limits<int64_t>::max();

  uint64_t line_count = 0;
  uint64_t skipped = 0;

  std::string line;
  while (std::getline(fin, line)) {
    if (line.empty()) continue;
    if (line[0] == '#' || line[0] == '%') continue;

    std::stringstream ss(line);
    if (!(ss >> u >> v >> t)) {
      skipped++;
      continue;
    }

    edges.push_back({u, v, t});
    min_t = std::min(min_t, t);
    line_count++;
  }

  fin.close();

  if (edges.empty()) {
    std::cerr << "No valid edges found.\n";
    return 1;
  }

  std::ofstream fout(output_path);
  if (!fout) {
    std::cerr << "Cannot open output file: " << output_path << "\n";
    return 1;
  }

  constexpr int64_t MONTH_SECONDS = 2592000;  // 30 days

  for (const auto& e : edges) {
    int64_t month_t = (e.t - min_t) / MONTH_SECONDS;
    fout << e.u << " " << e.v << " " << month_t << "\n";
  }

  fout.close();

  std::cerr << "Loaded edges: " << edges.size() << "\n";
  std::cerr << "Skipped malformed lines: " << skipped << "\n";
  std::cerr << "min_t: " << min_t << "\n";
  std::cerr << "Wrote output: " << output_path << "\n";

  return 0;
}