#include "core/TemporalEdge.h"
#include "core/LigraTypes.h"
#include "generators/TemporalEdgeStream.h"

#include <algorithm>
#include <vector>

#include "gtest/gtest.h"

namespace generators {

TEST(TemporalEdgeStreamTest, ItWorks) {
  size_t num_edges = 10000;
  core::VertexId min_allowed_vertex_id = 0;
  core::VertexId max_allowed_vertex_id = 10;
  TemporalEdgeStream edge_stream(num_edges, min_allowed_vertex_id,
                                 max_allowed_vertex_id);

  // We haven't started consuming from the stream yet.
  EXPECT_EQ(edge_stream.empty(), false);

  std::vector<TemporalEdge> edges(num_edges);

  // Materializing the stream into an std::vector triggers edge stream
  // generation.
  size_t i = 0;
  while (!edge_stream.empty()) {
    ++edge_stream;  // NOTE: iterator interface in TemporalEdgeStream.
    edges[i] = *edge_stream;
    ++i;
  }
  // Check that materializing onto a vector produces right number of edges.
  EXPECT_EQ(edges.size(), num_edges);

  // Now the stream is empty, given that all its edges have been consumed.
  EXPECT_EQ(edge_stream.empty(), true);

  // Because we asked the stream to generate only up to 10 vertices for 1000
  // edges, we're very likely to have covered all vertex ids in the allowed
  // range.
  EXPECT_EQ(edge_stream.MinVertexId(), min_allowed_vertex_id);
  EXPECT_EQ(edge_stream.MaxVertexId(), max_allowed_vertex_id);
}

TEST(TemporalEdgeStreamDeathTest, ItFailsToRetrieveVertexIdsIfPartialStream) {
  // Non-zero number of edges.
  TemporalEdgeStream edge_stream(10, 0, 1);
  EXPECT_EQ(edge_stream.empty(), false);

  ASSERT_DEATH(edge_stream.MinVertexId(), ".* vertex id .* partial stream.");
  ASSERT_DEATH(edge_stream.MaxVertexId(), ".* vertex id .* partial stream.");
}

}  // namespace generators

int main(int argc, char** argv) {
  google::InitGoogleLogging(argv[0]);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
