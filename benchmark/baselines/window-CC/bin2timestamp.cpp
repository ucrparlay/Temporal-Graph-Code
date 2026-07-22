#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class DataType : std::uint8_t {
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
  FLOAT64 = 31,
};

struct Header {
  std::uint64_t num_vertices = 0;
  std::uint64_t num_unique_edges = 0;
  std::uint64_t total_updates = 0;
  bool is_signal_graph = false;
  DataType vertex_id_type = DataType::NONE;
  DataType timestamp_type = DataType::NONE;
  bool is_directed = false;
  DataType weight_type = DataType::NONE;
};

constexpr std::size_t kHeaderBytes = 32;

[[nodiscard]] bool host_is_little_endian() {
  const std::uint16_t x = 1;
  return *reinterpret_cast<const std::uint8_t*>(&x) == 1;
}

template <typename T>
[[nodiscard]] T load_unaligned(const std::uint8_t* p) {
  T value{};
  std::memcpy(&value, p, sizeof(T));
  return value;
}

[[nodiscard]] std::size_t type_size(DataType type) {
  switch (type) {
    case DataType::NONE:
      return 0;
    case DataType::UINT8:
    case DataType::INT8:
      return 1;
    case DataType::UINT16:
    case DataType::INT16:
      return 2;
    case DataType::UINT32:
    case DataType::INT32:
    case DataType::FLOAT32:
      return 4;
    case DataType::UINT64:
    case DataType::INT64:
    case DataType::FLOAT64:
      return 8;
  }
  return 0;
}

[[nodiscard]] const char* type_name(DataType type) {
  switch (type) {
    case DataType::NONE: return "NONE";
    case DataType::UINT8: return "UINT8";
    case DataType::UINT16: return "UINT16";
    case DataType::UINT32: return "UINT32";
    case DataType::UINT64: return "UINT64";
    case DataType::INT8: return "INT8";
    case DataType::INT16: return "INT16";
    case DataType::INT32: return "INT32";
    case DataType::INT64: return "INT64";
    case DataType::FLOAT32: return "FLOAT32";
    case DataType::FLOAT64: return "FLOAT64";
  }
  return "UNKNOWN";
}

[[nodiscard]] bool is_integer_type(DataType type) {
  switch (type) {
    case DataType::UINT8:
    case DataType::UINT16:
    case DataType::UINT32:
    case DataType::UINT64:
    case DataType::INT8:
    case DataType::INT16:
    case DataType::INT32:
    case DataType::INT64:
      return true;
    case DataType::NONE:
    case DataType::FLOAT32:
    case DataType::FLOAT64:
      return false;
  }
  return false;
}

[[nodiscard]] std::uint64_t read_unsigned_integer(const std::uint8_t* p,
                                                  DataType type) {
  switch (type) {
    case DataType::UINT8: return load_unaligned<std::uint8_t>(p);
    case DataType::UINT16: return load_unaligned<std::uint16_t>(p);
    case DataType::UINT32: return load_unaligned<std::uint32_t>(p);
    case DataType::UINT64: return load_unaligned<std::uint64_t>(p);
    default:
      throw std::runtime_error("vertex IDs must use an unsigned integer type");
  }
}

[[nodiscard]] std::int64_t read_timestamp_integer(const std::uint8_t* p,
                                                  DataType type) {
  switch (type) {
    case DataType::UINT8:
      return static_cast<std::int64_t>(load_unaligned<std::uint8_t>(p));
    case DataType::UINT16:
      return static_cast<std::int64_t>(load_unaligned<std::uint16_t>(p));
    case DataType::UINT32:
      return static_cast<std::int64_t>(load_unaligned<std::uint32_t>(p));
    case DataType::UINT64: {
      const auto value = load_unaligned<std::uint64_t>(p);
      if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::runtime_error("UINT64 timestamp exceeds INT64_MAX");
      }
      return static_cast<std::int64_t>(value);
    }
    case DataType::INT8: return load_unaligned<std::int8_t>(p);
    case DataType::INT16: return load_unaligned<std::int16_t>(p);
    case DataType::INT32: return load_unaligned<std::int32_t>(p);
    case DataType::INT64: return load_unaligned<std::int64_t>(p);
    default:
      throw std::runtime_error("timestamp must use an integer type");
  }
}

[[nodiscard]] Header parse_header(const std::array<std::uint8_t, kHeaderBytes>& raw) {
  Header h;
  h.num_vertices = load_unaligned<std::uint64_t>(raw.data() + 0);
  h.num_unique_edges = load_unaligned<std::uint64_t>(raw.data() + 8);
  h.total_updates = load_unaligned<std::uint64_t>(raw.data() + 16);
  h.is_signal_graph = raw[24] != 0;
  h.vertex_id_type = static_cast<DataType>(raw[25]);
  h.timestamp_type = static_cast<DataType>(raw[26]);
  h.is_directed = raw[27] != 0;
  h.weight_type = static_cast<DataType>(raw[28]);
  return h;
}

class BufferedTextWriter {
 public:
  explicit BufferedTextWriter(const std::string& path,
                              std::size_t capacity = 8ULL * 1024 * 1024)
      : out_(path, std::ios::binary | std::ios::trunc), buffer_(capacity) {
    if (!out_) {
      throw std::runtime_error("cannot open output file: " + path);
    }
  }

  ~BufferedTextWriter() {
    try {
      flush();
    } catch (...) {
    }
  }

  void write_edge(std::uint64_t src, std::uint64_t dst, std::int64_t ts) {
    // 3 maximum-width integers + two spaces + newline fit comfortably.
    ensure_space(96);
    append_integer(src);
    buffer_[used_++] = ' ';
    append_integer(dst);
    buffer_[used_++] = ' ';
    append_integer(ts);
    buffer_[used_++] = '\n';
  }

  void flush() {
    if (used_ == 0) return;
    out_.write(buffer_.data(), static_cast<std::streamsize>(used_));
    if (!out_) {
      throw std::runtime_error("failed while writing output file");
    }
    used_ = 0;
  }

 private:
  template <typename T>
  void append_integer(T value) {
    char* begin = buffer_.data() + used_;
    char* end = buffer_.data() + buffer_.size();
    const auto result = std::to_chars(begin, end, value);
    if (result.ec != std::errc{}) {
      throw std::runtime_error("integer-to-text conversion failed");
    }
    used_ += static_cast<std::size_t>(result.ptr - begin);
  }

  void ensure_space(std::size_t needed) {
    if (buffer_.size() - used_ < needed) flush();
  }

  std::ofstream out_;
  std::vector<char> buffer_;
  std::size_t used_ = 0;
};

void print_usage(const char* program) {
  std::cerr << "Usage: " << program << " <GraphTide-input.bin> <output.txt>\n"
            << "Output format: one directed temporal edge per line: src dst timestamp\n";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    print_usage(argv[0]);
    return 1;
  }

  if (!host_is_little_endian()) {
    std::cerr << "Error: GraphTide files are little-endian; this converter currently "
                 "requires a little-endian machine.\n";
    return 1;
  }

  const std::string input_path = argv[1];
  const std::string output_path = argv[2];

  try {
    std::ifstream in(input_path, std::ios::binary);
    if (!in) {
      throw std::runtime_error("cannot open input file: " + input_path);
    }

    std::array<std::uint8_t, kHeaderBytes> raw_header{};
    in.read(reinterpret_cast<char*>(raw_header.data()),
            static_cast<std::streamsize>(raw_header.size()));
    if (in.gcount() != static_cast<std::streamsize>(raw_header.size())) {
      throw std::runtime_error("input is shorter than the 32-byte GraphTide header");
    }

    const Header h = parse_header(raw_header);

    if (!h.is_signal_graph) {
      throw std::runtime_error(
          "this converter accepts signal graphs only; update graphs contain an "
          "insert/delete byte that cannot be represented by three text columns");
    }
    if (!h.is_directed) {
      std::cerr << "Warning: header marks this graph as undirected; edges will still "
                   "be emitted exactly once in stored src-dst order.\n";
    }
    if (!is_integer_type(h.vertex_id_type) ||
        h.vertex_id_type == DataType::INT8 ||
        h.vertex_id_type == DataType::INT16 ||
        h.vertex_id_type == DataType::INT32 ||
        h.vertex_id_type == DataType::INT64) {
      throw std::runtime_error(std::string("unsupported vertex ID type: ") +
                               type_name(h.vertex_id_type) +
                               "; expected UINT8/16/32/64");
    }
    if (!is_integer_type(h.timestamp_type)) {
      throw std::runtime_error(std::string("unsupported timestamp type: ") +
                               type_name(h.timestamp_type) +
                               "; this pipeline requires integer timestamps");
    }

    const std::size_t vertex_bytes = type_size(h.vertex_id_type);
    const std::size_t timestamp_bytes = type_size(h.timestamp_type);
    const std::size_t weight_bytes = type_size(h.weight_type);
    const std::size_t row_bytes = 2 * vertex_bytes + timestamp_bytes + weight_bytes;
    if (row_bytes == 0) {
      throw std::runtime_error("invalid zero-byte row layout");
    }

    in.seekg(0, std::ios::end);
    const std::streamoff file_size_signed = in.tellg();
    if (file_size_signed < 0) {
      throw std::runtime_error("failed to determine input file size");
    }
    const auto file_size = static_cast<std::uint64_t>(file_size_signed);
    const std::uint64_t expected_size =
        kHeaderBytes + h.total_updates * static_cast<std::uint64_t>(row_bytes);
    if (file_size != expected_size) {
      throw std::runtime_error(
          "file-size/header mismatch: actual=" + std::to_string(file_size) +
          ", expected=" + std::to_string(expected_size) +
          " (header + total_updates * row_size)");
    }
    in.seekg(static_cast<std::streamoff>(kHeaderBytes), std::ios::beg);

    std::cerr << "GraphTide header\n"
              << "  vertices       : " << h.num_vertices << '\n'
              << "  unique edges   : " << h.num_unique_edges << '\n'
              << "  total updates  : " << h.total_updates << '\n'
              << "  signal graph   : " << (h.is_signal_graph ? "true" : "false") << '\n'
              << "  directed       : " << (h.is_directed ? "true" : "false") << '\n'
              << "  vertex ID type : " << type_name(h.vertex_id_type) << '\n'
              << "  timestamp type : " << type_name(h.timestamp_type) << '\n'
              << "  weight type    : " << type_name(h.weight_type) << '\n'
              << "  row bytes      : " << row_bytes << '\n';

    constexpr std::size_t kTargetChunkBytes = 64ULL * 1024 * 1024;
    const std::size_t rows_per_chunk =
        std::max<std::size_t>(1, kTargetChunkBytes / row_bytes);
    std::vector<std::uint8_t> chunk(rows_per_chunk * row_bytes);
    BufferedTextWriter writer(output_path);

    std::uint64_t processed = 0;
    std::uint64_t next_progress = 100'000'000ULL;
    std::int64_t min_timestamp = std::numeric_limits<std::int64_t>::max();
    std::int64_t max_timestamp = std::numeric_limits<std::int64_t>::min();

    while (processed < h.total_updates) {
      const std::uint64_t remaining = h.total_updates - processed;
      const std::size_t rows = static_cast<std::size_t>(
          std::min<std::uint64_t>(remaining, rows_per_chunk));
      const std::size_t bytes = rows * row_bytes;

      in.read(reinterpret_cast<char*>(chunk.data()),
              static_cast<std::streamsize>(bytes));
      if (in.gcount() != static_cast<std::streamsize>(bytes)) {
        throw std::runtime_error("unexpected EOF while reading graph rows");
      }

      for (std::size_t i = 0; i < rows; ++i) {
        const std::uint8_t* row = chunk.data() + i * row_bytes;
        const std::uint64_t src = read_unsigned_integer(row, h.vertex_id_type);
        const std::uint64_t dst =
            read_unsigned_integer(row + vertex_bytes, h.vertex_id_type);
        const std::int64_t ts = read_timestamp_integer(
            row + 2 * vertex_bytes, h.timestamp_type);
        min_timestamp = std::min(min_timestamp, ts);
        max_timestamp = std::max(max_timestamp, ts);
        writer.write_edge(src, dst, ts);
      }

      processed += rows;
      if (processed >= next_progress || processed == h.total_updates) {
        const double pct = h.total_updates == 0
                               ? 100.0
                               : 100.0 * static_cast<double>(processed) /
                                     static_cast<double>(h.total_updates);
        std::cerr << "  converted " << processed << "/" << h.total_updates
                  << " rows (" << pct << "%)\n";
        while (next_progress <= processed) next_progress += 100'000'000ULL;
      }
    }

    writer.flush();
    if (h.total_updates > 0) {
      std::cerr << "  min timestamp   : " << min_timestamp << '\n'
                << "  max timestamp   : " << max_timestamp << '\n';
    }
    std::cerr << "Done: " << output_path << '\n';
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << '\n';
    return 1;
  }
}