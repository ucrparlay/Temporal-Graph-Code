#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "include/Graph.h"
#include "include/t_triangle_counting.h"

using namespace std;
using Clock = chrono::steady_clock;

static double ElapsedSeconds(Clock::time_point start)
{
    return chrono::duration<double>(
        Clock::now() - start).count();
}

// Enable with ETTC_DEBUG=1. No per-stage logging in normal benchmark runs.
static void DebugStage(const char* stage)
{
    const char* env = std::getenv("ETTC_DEBUG");
    if (env && string(env) == "1") {
        cerr << "[ettc_debug] " << stage << endl;
    }
}

// Headerless timestamp.txt: one directed (u, v, t) record per line.
// Both scans are included in load_s, not preprocessing_s.
static TemporalGraph LoadCheckedTemporalGraph(const string& path)
{
    ifstream in(path);
    if (!in) throw runtime_error("Cannot open graph file: " + path);

    const uint64_t id_max =
        static_cast<uint64_t>(numeric_limits<VertexEdgeId>::max());
    uint64_t n = 0, m = 0;
    int64_t u = 0, v = 0;
    TemporalTime t = 0;

    // Pass 1: determine n and m, validating every record.
    while (in >> ws, in.peek() != char_traits<char>::eof()) {
        if (!(in >> u >> v >> t))
            throw runtime_error("Invalid edge at record " + to_string(m + 1));
        if (u < 0 || v < 0 ||
            static_cast<uint64_t>(u) >= id_max ||
            static_cast<uint64_t>(v) >= id_max)
            throw runtime_error("Vertex ID out of range");
        n = max(n, static_cast<uint64_t>(max(u, v)) + 1);
        if (m == id_max) throw overflow_error("Too many edges for VertexEdgeId");
        ++m;
    }
    if (in.bad() || !in.eof() || m == 0)
        throw runtime_error("Empty or unreadable graph file");

    // Pass 2: allocate exactly m records and load them.
    in.clear();
    in.seekg(0);
    if (!in) throw runtime_error("Cannot rewind graph file");
    TemporalGraph graph(static_cast<VertexEdgeId>(n),
                        static_cast<VertexEdgeId>(m));
    unique_ptr<TemporalEdge[]> guard(graph.temporal_edges_);
    for (uint64_t i = 0; i < m; ++i) {
        if (!(in >> u >> v >> t) || u < 0 || v < 0 ||
            static_cast<uint64_t>(u) >= n || static_cast<uint64_t>(v) >= n)
            throw runtime_error("Invalid edge in second scan at record " + to_string(i + 1));
        graph.temporal_edges_[i].src_ = static_cast<VertexEdgeId>(u);
        graph.temporal_edges_[i].dst_ = static_cast<VertexEdgeId>(v);
        graph.temporal_edges_[i].time_ = t;
    }
    in >> ws;
    if (in.bad() || in.peek() != char_traits<char>::eof())
        throw runtime_error("Graph changed or read failed during second scan");
    guard.release();
    return graph;
}

// Remove only self-loops, in place. Preserve direction, timestamps,
// and every non-self-loop temporal edge (including repeated edges).
static VertexEdgeId RemoveSelfLoops(TemporalGraph& graph)
{
    const VertexEdgeId old_m = graph.num_edges_;
    VertexEdgeId valid_m = 0;

    for (VertexEdgeId i = 0; i < old_m; ++i) {
        const auto& edge = graph.temporal_edges_[i];
        if (edge.src_ == edge.dst_) {
            continue;
        }

        if (valid_m != i) {
            graph.temporal_edges_[valid_m] = edge;
        }
        ++valid_m;
    }

    graph.num_edges_ = valid_m;
    return old_m - valid_m;
}

int main(int argc, char* argv[])
{
    if (argc != 6) {
        cerr << "Usage: ./ettc <graph_file> <query_file>"
             << " <output_prefix> <warmup_rounds> <rounds>"
             << endl;
        return EXIT_FAILURE;
    }

    try {
        const string graph_file = argv[1];
        const string query_file = argv[2];
        const string output_prefix = argv[3];

        const int warmup_rounds = stoi(argv[4]);
        const int rounds = stoi(argv[5]);

        if (warmup_rounds < 0 || rounds <= 0) {
            throw runtime_error("Invalid benchmark rounds");
        }

        cout << fixed << setprecision(9);

        // ==========================================
        // Load queries.
        // ==========================================

        ifstream query_input(query_file);
        if (!query_input) {
            throw runtime_error("Cannot open query file");
        }

        vector<TemporalTime> deltas;

        for (;;) {
            query_input >> ws;
            if (query_input.bad()) {
                throw runtime_error("Error reading query file");
            }
            if (query_input.eof()) {
                break;
            }

            TemporalTime delta = 0;
            if (!(query_input >> delta) || delta < 0) {
                throw runtime_error("Invalid delta query file");
            }
            deltas.push_back(delta);
        }

        if (deltas.empty()) {
            throw runtime_error("Empty delta query file");
        }

        cout << "[ettc]"
             << " graph_type=timestamp"
             << " num_queries=" << deltas.size()
             << " warmup=" << warmup_rounds
             << " rounds=" << rounds
             << " bidirectional=false"
             << endl;

        // ==========================================
        // Load original graph.
        // Disk I/O is excluded from preprocessing.
        // ==========================================

        DebugStage("LoadCheckedTemporalGraph");
        auto start = Clock::now();

        TemporalGraph temporal_graph =
            LoadCheckedTemporalGraph(graph_file);

        const double load_s = ElapsedSeconds(start);

        // ==========================================
        // One-time preprocessing: remove self-loops.
        // Count the filtering pass as preprocessing.
        // ==========================================

        DebugStage("RemoveSelfLoops");
        start = Clock::now();

        const VertexEdgeId original_m = temporal_graph.num_edges_;
        const VertexEdgeId removed_loops =
            RemoveSelfLoops(temporal_graph);

        const double filter_s = ElapsedSeconds(start);

        // Keep logging outside the measured filtering interval.
        cout << "[ettc_input]"
             << " n=" << temporal_graph.num_vertices_
             << " original_edges=" << original_m
             << " valid_edges=" << temporal_graph.num_edges_
             << " removed_self_loops=" << removed_loops
             << endl;

        // ==========================================
        // One-time preprocessing: original ETTC.
        // ==========================================

        start = Clock::now();

        DebugStage("ExtractStaticGraph");
        Graph static_graph =
            temporal_graph.ExtractStaticGraph();

        DebugStage("static convertToCSR");
        CSRGraph static_csr_graph =
            static_graph.convertToCSR();

        DebugStage("temporal convertToCSR");
        CSRTemporalGraph csr_temporal_graph =
            temporal_graph.convertToCSR();

        DebugStage("findDegenOrdering");
        static_csr_graph.findDegenOrdering();

        DebugStage("temporal relabelByDegenOrder");
        csr_temporal_graph.relabelByDegenOrder(
            static_csr_graph.degen_order_,
            static_csr_graph.sort_by_degen_);

        DebugStage("static relabelByDegenOrder");
        static_csr_graph.relabelByDegenOrder();

        DebugStage("construct CSRDAG");
        CSRDAG csr_dag(static_csr_graph);

        DebugStage("extractMultGraph");
        CSRGraph mult_graph =
            csr_temporal_graph.extractMultGraph();

        DebugStage("reloadTimes");
        csr_temporal_graph.reloadTimes();

        DebugStage("compute highest_mult");
        VertexEdgeId highest_mult = 0;

        for (VertexEdgeId i = 0; i < mult_graph.num_edges_; ++i) {
            const VertexEdgeId l = mult_graph.temporal_start_pos_[i];
            const VertexEdgeId r = mult_graph.temporal_start_pos_[i + 1];

            if (l < 0 || r < l || r > csr_temporal_graph.num_edges_) {
                throw runtime_error("Invalid ETTC temporal multiplicity range");
            }

            highest_mult = max(highest_mult, r - l);
        }

        // ETTC allocates temporary counting arrays of 64 * highest_mult.
        if (highest_mult > numeric_limits<VertexEdgeId>::max() / 64) {
            throw overflow_error("ETTC counting-array length overflow");
        }

        // Release intermediate structures.
        DebugStage("free static_graph");
        static_graph.deleteGraph();

        DebugStage("free temporal_graph");
        temporal_graph.deleteGraph();

        DebugStage("free degeneracy ordering");
        delete[] static_csr_graph.degen_order_;
        delete[] static_csr_graph.sort_by_degen_;

        DebugStage("free static_csr_graph");
        static_csr_graph.deleteGraph();

        // Only the outgoing DAG is used by counting.
        DebugStage("free in_edge_dag");
        csr_dag.in_edge_dag_.deleteGraph();

        const double preprocessing_s =
            filter_s + ElapsedSeconds(start);

        const uint64_t n = csr_temporal_graph.num_vertices_;
        const uint64_t m = csr_temporal_graph.num_edges_;

        cout << "[ettc_preprocessing]"
             << " n=" << n
             << " m=" << m
             << " load_s=" << load_s
             << " preprocessing_s=" << preprocessing_s
             << endl;

        // ==========================================
        // Persistent auxiliary index memory.
        // Original temporal CSR and temporary arrays
        // are excluded.
        // ==========================================

        const uint64_t dag_edges =
            csr_dag.out_edge_dag_.num_edges_;

        const uint64_t mult_edges = mult_graph.num_edges_;
        const uint64_t id_bytes = sizeof(VertexEdgeId);

        const uint64_t dag_bytes =
            (n + 1 + dag_edges) * id_bytes;

        const uint64_t mult_offsets_bytes =
            (n + 1) * id_bytes;

        const uint64_t mult_neighbors_bytes =
            mult_edges * id_bytes;

        // ETTC's extractMultGraph() allocates m+1 entries.
        const uint64_t mult_positions_bytes =
            (m + 1) * id_bytes;

        const uint64_t timestamp_bytes =
            m * sizeof(*csr_temporal_graph.times_);

        const uint64_t index_memory_bytes =
            dag_bytes +
            mult_offsets_bytes +
            mult_neighbors_bytes +
            mult_positions_bytes +
            timestamp_bytes;

        cout << "[ettc_memory]"
             << " dag_bytes=" << dag_bytes
             << " mult_offsets_bytes=" << mult_offsets_bytes
             << " mult_neighbors_bytes=" << mult_neighbors_bytes
             << " mult_positions_bytes=" << mult_positions_bytes
             << " timestamp_bytes=" << timestamp_bytes
             << " index_memory_bytes=" << index_memory_bytes
             << " index_memory_gb=" << index_memory_bytes / 1e9
             << endl;

        cout << "[ettc_info]"
             << " static_edges=" << dag_edges
             << " degeneracy=" << csr_dag.out_edge_dag_.maxDegree()
             << " highest_mult=" << highest_mult
             << endl;

        // ==========================================
        // Warmup and measured rounds.
        // ==========================================

        double measured_total_s = 0.0;

        for (int r = -warmup_rounds; r < rounds; ++r) {
            double round_s = 0.0;

            for (size_t q = 0; q < deltas.size(); ++q) {
                const TemporalTime d = deltas[q];

                DebugStage("countTemporalTriangle");

                auto query_start = Clock::now();

                MotifCounter motif_counter;

                motif_counter.countTemporalTriangle(
                    csr_dag.out_edge_dag_,
                    csr_temporal_graph,
                    mult_graph,
                    highest_mult,
                    d, d, d);

                const double count_s = ElapsedSeconds(query_start);

                // Read and save results before freeing counting buffers.
                // This work is outside the measured query interval.
                const auto static_triangles =
                    motif_counter.static_triangles_count_;

                Count temporal_triangles = 0;
                for (int i = 0; i < 8; ++i) {
                    temporal_triangles +=
                        motif_counter.motif_type_counts_[i];
                }

                if (r == 0) {
                    const string output_file =
                        output_prefix + "_" +
                        to_string(q) + ".txt";

                    motif_counter.printCountsFile(
                        output_file.c_str());
                }

                // Include freeMemory() in query time, as before.
                DebugStage("free motif counter");
                const auto free_start = Clock::now();
                motif_counter.freeMemory();
                const double query_s =
                    count_s + ElapsedSeconds(free_start);

                round_s += query_s;

                cout << "[ettc_query]"
                     << " round=" << r
                     << " query=" << q
                     << " delta=" << d
                     << " time_s=" << query_s
                     << " static_triangles=" << static_triangles
                     << " temporal_triangles=" << temporal_triangles
                     << endl;
            }

            if (r >= 0) {
                measured_total_s += round_s;
            }

            cout << "[ettc_round]"
                 << " round=" << r
                 << " total_s=" << round_s
                 << endl;
        }

        // ==========================================
        // Final statistics.
        // ==========================================

        const double query_total_s = measured_total_s / rounds;

        cout << "[total] ttc_s=" << query_total_s << endl;
        cout << "[total] queries=" << deltas.size() << endl;

        // ==========================================
        // Release persistent structures.
        // ==========================================

        DebugStage("free mult_graph");
        delete[] mult_graph.temporal_start_pos_;
        mult_graph.deleteGraph();

        DebugStage("free out_edge_dag");
        csr_dag.out_edge_dag_.deleteGraph();

        DebugStage("free csr_temporal_graph");
        csr_temporal_graph.deleteGraph();

        DebugStage("done");
        return EXIT_SUCCESS;

    } catch (const exception& e) {
        cerr << "[ettc_error] " << e.what() << endl;
        return EXIT_FAILURE;
    }
}
