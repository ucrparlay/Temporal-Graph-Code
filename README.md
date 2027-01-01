# ParTG

ParTG is a general-purpose parallel framework for temporal graph analytics,
implemented in C++20. It supports both timestamp-based and interval-based
temporal graphs through a unified programming interface, with multiple
underlying graph containers and flexible temporal predicates.

> **Paper (Full Version):** The full version of our paper, *ParTG: A Unified Framework for Temporal Graph Analytics* (including Appendices A--C on ParTG-CPAM, parallel temporal triangle counting, and detailed comparison with Kairos), is available at [`ParTG_full.pdf`](ParTG_full.pdf).

ParTG supports a range of temporal graph analytics, including:

| Timestamp-based Graphs | Interval-based Graphs |
| --- | --- |
| Connected Components (CC) | Breadth-First Search (BFS) |
| Strongly Connected Components (SCC) | Connected Components (CC) |
| k-Core | k-Core |
| Pairwise Connectivity (PC) | Pairwise Connectivity (PC) |
| Earliest Arrival (EA) | |
| Temporal Triangle Counting (TTC) | |

## Repository Layout

| Directory | Description |
| --- | --- |
| [`include/`](include/) | Core temporal graph interfaces, temporal predicates, and graph operations |
| [`include/containers/`](include/containers/) | Underlying graph containers, including timestamp-sorted CSR, flat blocked interval tree (`ParTG-IT`), and cover-and-filter CPAM (`ParTG-CPAM`) |
| [`include/utils/`](include/utils/) | Auxiliary data structures and utilities |
| [`benchmark/algorithms/`](benchmark/algorithms/) | Graph algorithm implementations |
| [`benchmark/drivers/`](benchmark/drivers/) | Benchmark drivers |
| [`baselines/`](baselines/) | Baseline implementations and adapters |
| [`third_party/`](third_party/) | Third-party libraries and dependencies |
| [`datasets/`](datasets/) | Dataset preparation, format conversion, and query generation |
| [`experiments/`](experiments/) | Scripts for reproducing the experiments |

### Temporal Containers

ParTG provides three primary parallel containers under [`include/containers/`](include/containers/):

| Container | Header | Graph Type | Description |
| --- | --- | --- | --- |
| `CSR` | [`csr.h`](include/containers/csr.h) | Timestamp | Timestamp-sorted CSR with binary-search range selection (`Before`, `After`, `Between`). |
| `OptimizedIntervalTreeContainer` (**ParTG-IT**) | [`optimized_interval_tree.h`](include/containers/optimized_interval_tree.h) | Interval | Flat-array blocked interval tree (`B=256`, `B_tree=512`) with start-sorted low-degree slices and exponential-search parallel `Cover`/`Overlap` queries. Default for `--interval_container=interval_tree`. |
| `CoverFilterCPAMContainer` (**ParTG-CPAM**) | [`cover_filter_cpam_container.h`](include/containers/cover_filter_cpam_container.h) | Interval | Cover-and-filter persistent nested CPAM (`K=32`, `IB=64`, `OB=16`) with zero-replay read-only `Cover` queries, fused disjoint batch updates, and single-pass CSR extraction. Default for `--interval_container=cpam` (tunable via `--cpam_target_k`, `--cpam_fixed_w`, `--cpam_store_dirty`). |

Earlier baseline prototypes ([`interval_tree.h`](include/containers/interval_tree.h) and [`blocked_cpam_container.h`](include/containers/blocked_cpam_container.h)) are retained for reference.

## Build

### Requirements

- Linux
- Git
- GCC with C++20 support
- CMake 3.18 or newer
- Make or Ninja

### Compilation

Clone the repository and initialize its submodules:

```bash
git clone --recurse-submodules https://github.com/ucrparlay/Temporal-Graph-Code.git
cd Temporal-Graph-Code
```

If the repository has already been cloned, initialize its submodules using:

```bash
git submodule update --init --recursive
```

Configure and build the project from the repository root:

```bash
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$(command -v g++)" \
    -DAMTREE_CXX="$(command -v g++)"

cmake --build build --parallel 4
```

The number of parallel compilation jobs can be adjusted according to
the available hardware resources.

The compiled benchmark executables are located in `build/benchmark/`.
Additional compilation steps are required for some external baselines.

## Programming Example

The following example demonstrates how to construct a timestamp-based
temporal graph and compute the out-degree of each vertex within a given
time window using a temporal predicate and the parallel `vertex_map`
interface.

Save the following code as `example.cpp` in the repository root.

```cpp
#include "temporal_graph.h"
#include <iostream>

int main() {
    using Graph = TemporalTimestampGraph<int>;
    using Edge = Graph::Edge;
    using Pred = Graph::Predicate;

    // Edges: (source, destination, weight, timestamp)
    parlay::sequence<Edge> edges = {
        {0, 1, 1, 5},
        {0, 2, 1, 15},
        {0, 3, 1, 25},
        {1, 3, 1, 15}
    };

    Graph graph(4, edges);

    // Compute out-degrees in the time window [10, 20].
    auto pred = Pred::Between(10, 20);
    VertexSet vertices = {0, 1, 2, 3};

    auto degrees = graph.vertex_map(vertices, [&](uintV u) {
        return graph.num_neighbors(u, {pred});
    });

    for (auto degree : degrees) {
        std::cout << degree << " ";
    }
    std::cout << "\n";
}
```

Compile and run the example on an x86-64 Linux machine:

```bash
g++ -std=c++20 -O3 -pthread -mcx16 \
    -Iinclude \
    -Ithird_party/parlaylib/include \
    -Ithird_party/PAM/include \
    -Ithird_party/CPAM/include \
    example.cpp -o build/partg_example

./build/partg_example
```

Expected output:

```text
1 1 0 0
```

The temporal predicate selects only edges whose timestamps fall within
the specified time window, and `vertex_map` computes the corresponding
out-degrees in parallel.

## Reproducing Experiments

After building ParTG, follow the steps below to reproduce the experiments.

### Step 1: Prepare Datasets

Set the dataset directory:

```bash
export DATASET_DIR=/path/to/datasets
```

Follow the instructions in [`datasets/README.md`](datasets/README.md)
to download the datasets, generate the required graph representations,
and prepare the query workloads.

Dataset preparation may take several hours due to the large size of
some graphs.

### Step 2: Build Baselines

Some baseline executables are built together with ParTG through the
main CMake configuration, while others require separate compilation.

See the [`experiments/`](experiments/) directory for experiment-specific
dependencies and baseline compilation instructions.

### Step 3: Run Experiments

The experimental scripts are organized into the following categories.

| Directory | Experiment |
| --- | --- |
| [`experiments/overall/`](experiments/overall/) | Overall performance comparisons |
| [`experiments/compare_with_static/`](experiments/compare_with_static/) | Comparisons with static graph algorithms |
| [`experiments/scalability/`](experiments/scalability/) | Parallel scalability |
| [`experiments/sensitivity/`](experiments/sensitivity/) | Sensitivity analysis |

For example, to run the timestamp-based connected components benchmark:

```bash
cd experiments/overall
bash timestamp_ours_cc.sh
```

Keep `DATASET_DIR` set throughout the experiments.
Experiment results are written to the corresponding log directories.

## License

Original code developed for this project is licensed under the
[MIT License](LICENSE).

Third-party code and materials, including vendored baselines, submodules,
datasets, and papers, are excluded from this project's MIT license and
remain subject to their respective copyright and license terms.