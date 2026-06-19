#pragma once
//
// our_graph_io.h
// -----------------------------------------------------------------------------
// Self-contained reader that lets the standalone KTFC baseline consume the
// Temporal-Graph project's native graph files, WITHOUT pulling in parlay /
// gflags / the project build system (KTFC still compiles with plain g++ -O3).
//
// It returns the temporal edges as raw (u, v, t) triples -- exactly what every
// KTFC `loadgraph` needs -- so each loadgraph only has to swap its text-parsing
// loop for a call to ReadTemporalEdges(...) and keep the rest unchanged.
//
// Two input formats are supported and auto-detected:
//
//   * "bin"  -- the project's native binary format (see include/io.h:
//               GraphHeader / InputGraph). This is what the benchmark feeds via
//               --format=bin, e.g. /data/.../signal_graphs/<name>.bin. Layout:
//
//                 32-byte header:
//                   uint64 num_vertices
//                   uint64 num_unique_edges
//                   uint64 total_updates
//                   uint8  if_signal_graph
//                   uint8  vertex_id_type   (DataType code, see below)
//                   uint8  timestamp_type   (DataType code)
//                   uint8  if_directed
//                   uint8  weight_type      (DataType code; NONE => no weight)
//                   (padding to 32 bytes)
//
//                 then `total_updates` fixed-size rows, each:
//                   [src][dst][timestamp]([weight])([update_info])
//                 weight is present iff weight_type != NONE; the trailing
//                 1-byte update_info is present iff the graph is NOT a signal
//                 graph (signal graphs are insert-only).
//
//   * "txt"  -- the legacy KTFC plain-text format: one edge per line "u v t"
//               (also tolerates commas / extra whitespace / a trailing weight).
//
// Detection: by the resolved path's extension (".bin" => binary, else text).
// Override with the env var KTFC_FORMAT=bin|txt.
//
// Path resolution (so the original `../data/<name>` convention keeps working
// while also supporting the benchmark's absolute paths):
//   * an argument containing '/' is used verbatim (absolute or relative path);
//   * a bare name is looked up under $KTFC_DATA_DIR (default "../data").
// e.g.  KTFC_DATA_DIR=/data/xding9001/GraphTide/signal_graphs ./query-baseline bluesky.bin ...
//
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ourio {

// A raw temporal edge as parsed from the input file (before KTFC remaps vertex
// ids / shifts timestamps). Kept as long long so any uint32/uint64 id or
// timestamp survives; KTFC casts vertex ids down to int as it always has.
struct RawEdge {
  long long u, v, t;
};

// DataType codes -- must match include/io.h's IO::DataType enum.
enum : uint8_t {
  DT_NONE = 0,
  DT_UINT8 = 10,
  DT_UINT16 = 11,
  DT_UINT32 = 12,
  DT_UINT64 = 13,
  DT_INT8 = 20,
  DT_INT16 = 21,
  DT_INT32 = 22,
  DT_INT64 = 23,
  DT_FLOAT32 = 30,
  DT_FLOAT64 = 31,
};

inline uint64_t dt_size(uint8_t dt) {
  switch (dt) {
    case DT_UINT8:
    case DT_INT8:
      return 1;
    case DT_UINT16:
    case DT_INT16:
      return 2;
    case DT_UINT32:
    case DT_INT32:
    case DT_FLOAT32:
      return 4;
    case DT_UINT64:
    case DT_INT64:
    case DT_FLOAT64:
      return 8;
    default:
      return 0;  // NONE
  }
}

// Read one integral field of the declared DataType and widen to long long.
inline long long read_int_field(const char* p, uint8_t dt) {
  switch (dt) {
    case DT_UINT8:
      return (long long)*reinterpret_cast<const uint8_t*>(p);
    case DT_UINT16:
      return (long long)*reinterpret_cast<const uint16_t*>(p);
    case DT_UINT32:
      return (long long)*reinterpret_cast<const uint32_t*>(p);
    case DT_UINT64:
      return (long long)*reinterpret_cast<const uint64_t*>(p);
    case DT_INT8:
      return (long long)*reinterpret_cast<const int8_t*>(p);
    case DT_INT16:
      return (long long)*reinterpret_cast<const int16_t*>(p);
    case DT_INT32:
      return (long long)*reinterpret_cast<const int32_t*>(p);
    case DT_INT64:
      return (long long)*reinterpret_cast<const int64_t*>(p);
    default:
      return 0;
  }
}

// Resolve a CLI graph argument to an actual filesystem path.
inline std::string resolve_path(const std::string& arg) {
  if (arg.find('/') != std::string::npos) return arg;  // absolute/relative path
  const char* dir_env = std::getenv("KTFC_DATA_DIR");
  std::string dir = dir_env ? std::string(dir_env) : std::string("../data");
  if (!dir.empty() && dir.back() != '/') dir += '/';
  return dir + arg;
}

inline bool ends_with(const std::string& s, const char* suffix) {
  size_t n = std::strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Read the project's native binary format (include/io.h). Reads at most
// `max_rows` rows (callers pass their EMAX so the fixed arcs[] array can't
// overflow on huge graphs).
inline std::vector<RawEdge> read_bin(const std::string& path, size_t max_rows) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd == -1)
    throw std::runtime_error("our_graph_io: cannot open " + path);

  struct stat st;
  if (fstat(fd, &st) == -1) {
    close(fd);
    throw std::runtime_error("our_graph_io: fstat failed for " + path);
  }
  size_t filesize = (size_t)st.st_size;
  if (filesize < 32) {
    close(fd);
    throw std::runtime_error("our_graph_io: file too small for header: " + path);
  }

  void* mapped = mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (mapped == MAP_FAILED)
    throw std::runtime_error("our_graph_io: mmap failed for " + path);

  const char* base = static_cast<const char*>(mapped);

  uint64_t num_vertices = 0, num_unique_edges = 0, total_updates = 0;
  std::memcpy(&num_vertices, base + 0, 8);
  std::memcpy(&num_unique_edges, base + 8, 8);
  std::memcpy(&total_updates, base + 16, 8);
  uint8_t if_signal = (uint8_t)base[24];
  uint8_t vid_type = (uint8_t)base[25];
  uint8_t ts_type = (uint8_t)base[26];
  uint8_t if_directed = (uint8_t)base[27];
  uint8_t wt_type = (uint8_t)base[28];
  (void)num_unique_edges;
  (void)if_directed;  // KTFC treats edges as undirected regardless.

  uint64_t vid_sz = dt_size(vid_type);
  uint64_t ts_sz = dt_size(ts_type);
  uint64_t wt_sz = dt_size(wt_type);
  if (vid_sz == 0 || ts_sz == 0) {
    munmap(mapped, filesize);
    throw std::runtime_error("our_graph_io: bad header (vertex/timestamp type) "
                             "in " + path);
  }

  const uint64_t header_size = 32;
  uint64_t row_size = 2 * vid_sz + ts_sz + wt_sz + (if_signal ? 0 : 1);
  uint64_t src_off = 0;
  uint64_t dst_off = src_off + vid_sz;
  uint64_t ts_off = dst_off + vid_sz;

  // Guard against a header that disagrees with the file size.
  uint64_t rows_in_file = (filesize - header_size) / row_size;
  if (total_updates > rows_in_file) total_updates = rows_in_file;

  uint64_t rows = total_updates;
  if (max_rows < rows) {
    std::fprintf(stderr,
                 "[our_graph_io] %s has %llu updates but reader cap is %zu; "
                 "reading first %zu (graph too large for this baseline).\n",
                 path.c_str(), (unsigned long long)total_updates, max_rows,
                 max_rows);
    rows = max_rows;
  }

  std::fprintf(stderr,
               "[our_graph_io] bin: %s n=%llu updates=%llu signal=%d "
               "vid=%uB ts=%uB wt=%uB -> reading %llu edges\n",
               path.c_str(), (unsigned long long)num_vertices,
               (unsigned long long)total_updates, (int)if_signal,
               (unsigned)vid_sz, (unsigned)ts_sz, (unsigned)wt_sz,
               (unsigned long long)rows);

  std::vector<RawEdge> out;
  out.reserve(rows);
  for (uint64_t i = 0; i < rows; ++i) {
    const char* row = base + header_size + row_size * i;
    long long u = read_int_field(row + src_off, vid_type);
    long long v = read_int_field(row + dst_off, vid_type);
    long long t = read_int_field(row + ts_off, ts_type);
    out.push_back({u, v, t});
  }
  munmap(mapped, filesize);
  return out;
}

// Legacy plain-text format: one edge per line, "u v t" (commas tolerated; any
// 4th column such as a weight is ignored).
inline std::vector<RawEdge> read_txt(const std::string& path, size_t max_rows) {
  std::ifstream fin(path);
  if (!fin) throw std::runtime_error("our_graph_io: cannot open " + path);

  std::vector<RawEdge> out;
  std::string line;
  while (out.size() < max_rows && std::getline(fin, line)) {
    if (line.empty() || line[0] == '#' || line[0] == '%') continue;
    for (char& c : line)
      if (c == ',' || c == '\t') c = ' ';
    std::istringstream iss(line);
    long long u, v, t;
    if (!(iss >> u >> v >> t)) continue;
    out.push_back({u, v, t});
  }
  return out;
}

// Resolve `arg`, pick the format, and return the raw temporal edges.
// `max_rows` (default unbounded) lets callers cap the count to their EMAX.
inline std::vector<RawEdge> ReadTemporalEdges(const std::string& arg,
                                              size_t max_rows = SIZE_MAX) {
  std::string path = resolve_path(arg);

  bool is_bin;
  const char* fmt = std::getenv("KTFC_FORMAT");
  if (fmt && std::strcmp(fmt, "bin") == 0) {
    is_bin = true;
  } else if (fmt && std::strcmp(fmt, "txt") == 0) {
    is_bin = false;
  } else {
    is_bin = ends_with(path, ".bin");
  }

  return is_bin ? read_bin(path, max_rows) : read_txt(path, max_rows);
}

}  // namespace ourio
