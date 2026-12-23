# Temporal Graph Code

C++20 implementations and benchmarks for parallel temporal graph processing.
The code supports timestamped and interval-based graph representations, with
benchmarks for connectivity, k-core queries, earliest-arrival paths, and temporal
triangle counting.

## Repository Layout

| Directory | Contents |
| --- | --- |
| [`include/`](include/) | Graph representations, temporal predicates, and graph APIs |
| [`benchmark/`](benchmark/) | Algorithms, benchmark drivers, and correctness checks |
| [`baselines/`](baselines/), [`third_party/`](third_party/) | Baseline implementations, adapters, and dependencies |
| [`datasets/`](datasets/), [`tools/`](tools/) | Dataset preparation and format conversion |
| [`experiments/`](experiments/) | Overall comparisons, scalability, and sensitivity experiments |
| [`tests/`](tests/) | Unit and regression tests |

## Build and Test

Requirements: Git, CMake 3.18 or newer, a C++20 compiler (GCC or Clang,
including Apple Clang), and Make or Ninja. From the repository root:

```sh
git submodule sync --recursive
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
(cd build && ctest --output-on-failure)
```

Submodules use public HTTPS URLs; keep their pinned revisions rather than using
`git submodule update --remote`. All CMake targets use the selected compiler.
To choose another compiler, configure a new build directory with
`-DCMAKE_CXX_COMPILER=/path/to/compiler`.

Alternatively, `./run_tests.sh` configures, builds, and runs the tests.
`BUILD_DIR` and `BUILD_JOBS` override its build directory and parallelism.

## Minimal Example

This example counts temporal triangles in a three-edge directed graph.
The input is a headerless text file with one `source destination timestamp`
record per line; the query file contains one time-span limit per line.

```sh
demo_dir=$(mktemp -d)
printf '0 1 1\n1 2 2\n0 2 3\n' > "$demo_dir/graph.txt"
printf '10\n' > "$demo_dir/queries.txt"

./build/benchmark/run_ttc \
  --input="$demo_dir/graph.txt" --format=txt \
  --graph_type=timestamp --bidirectional=false \
  --ttc_query_file="$demo_dir/queries.txt" \
  --rounds=1 --warmup_rounds=0 --ttc_check=true
```

The result should contain one temporal triangle. `--ttc_check=true` also
compares the result against an independent brute-force reference for small graphs.

## Datasets and Experiments

Prepare full datasets separately using the scripts under [`datasets/`](datasets/).
Set the output directory and install the preparation dependencies first:

```sh
export DATASET_DIR=/path/to/datasets
python3 -m pip install -r datasets/requirements.txt
```

See [`datasets/README.md`](datasets/README.md) for setup and [`experiments/`](experiments/)
for experiment scripts. Before running a full experiment, review the selected
script's dataset paths, thread counts, and baseline executable locations.

## License

Original code developed for this project is licensed under the [MIT License](LICENSE).

Third-party code and materials, including vendored baselines, submodules,
datasets, and papers, are excluded from this project's MIT license and remain
subject to their respective copyright and license terms. Where no third-party
license is provided, this repository grants no additional permissions for those
materials.
