#define WEIGHTED_TEMPORAL 1

#include <cstdlib>
#include <iostream>

#include "core/LigraTypes.h"
#include "generators/TemporalEdgeStream.h"

#include <stxxl.h>
#include <stxxl/stream>
#include <stxxl/vector>

int main(int argc, char* argv[]) {
  using namespace core;
  using namespace generators;

  if (argc != 4) {
    std::cout << "Usage: " << argv[0];
    std::cout << " num_edges max_vertices logfile" << std::endl;
    std::cout << " num_edges     - number of temporal edges" << std::endl;
    std::cout << " max_vertices  - max number of vertices" << std::endl;
    std::cout << " logfile       - filename for output" << std::endl;

    return 0;
  }

  uint64_t num_edges = strtoull(argv[1], NULL, 10);
  uint64_t max_vertices = strtoull(argv[2], NULL, 10);
  std::string filename(argv[3]);

  TemporalEdgeStream edge_stream(num_edges, 0, max_vertices);

  // TODO(jmftrindade): Here instead of using this stxxl business to materialize
  // temporal edges into a text file, we should instead use Julian's code from
  // ligra and PBBS to write all edges to a file. That code is a lot more
  // efficient than this, and doesn't require an additional dependency. We don't
  // want so many dependencies otherwise people who need to use it won't.
  //
  // For this, you can take a look at utils/graphIO.h from ligra, as well as the
  // implementation of wghTemporaltoSNAP utils tool
  //
  // Update here: this can be done by using the logic behind
  // readWghTemporalSNAP. What that does is it reads an array of temporal edges
  // from file. I need the reverse here: write an array of wghEdgeTemporal onto
  // a file. I could look for examples of adjacencyList to SNAP conversion.
  typedef stxxl::stream::sort<TemporalEdgeStream, TemporalEdgeCmp> SortedStream;
  stxxl::internal_size_type max_memory_bytes = 1024 * 1024 * 1024;
  SortedStream sorted_stream(edge_stream, TemporalEdgeCmp(), max_memory_bytes);

  // Put it in an external-memory vector.
  stxxl::vector<TemporalEdge> ext_edge_vec(num_edges);
  stxxl::vector<TemporalEdge>::iterator new_end =
      stxxl::stream::materialize(sorted_stream, ext_edge_vec.begin());
  ext_edge_vec.resize(new_end - ext_edge_vec.begin());

  // Write to file.
  // TODO: use stxxl::syscall_file instead of std::copy.
  std::fstream out(filename, std::ios::out);
  std::copy(ext_edge_vec.begin(), ext_edge_vec.end(),
            std::ostream_iterator<TemporalEdge>(out));
  std::cout << std::endl
            << "Edges written to '" << filename << "'." << std::endl;

  return 0;
}
