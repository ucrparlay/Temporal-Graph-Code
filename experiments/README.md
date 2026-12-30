# Experiments

This directory contains scripts for reproducing the experimental
evaluation of ParTG.

| Directory | Description |
| --- | --- |
| [`overall/`](overall/) | Overall performance comparisons |
| [`compare_with_static/`](compare_with_static/) | Runtime overhead compared with static graph algorithms |
| [`scalability/`](scalability/) | Parallel scalability |
| [`sensitivity/`](sensitivity/) | Sensitivity to query window size and edge duration |

## Prerequisites

Before running the experiments:

1. Build ParTG following the instructions in the
   [main README](../README.md).
2. Prepare the datasets following the
   [dataset preparation instructions](../datasets/README.md).
3. Build the external baselines described below.

Make sure the dataset directory is set:

```bash
export DATASET_DIR=/path/to/datasets
```

Use an absolute path for `DATASET_DIR` and keep it set throughout
the experiments.

The compilation commands below should be executed from the repository root.

## Building Baselines

The following table summarizes the baselines evaluated in the paper.

| Baseline | Problem | Executable |
| --- | --- | --- |
| AM-tree | PC | `build/baselines/am_tree_pc_timestamp` |
| AM-tree | PC | `build/baselines/am_tree_pc_interval` |
| POEC | PC | `build/baselines/oec_pc` |
| TGLib | EA | `build/baselines/run_tglib_ea` |
| TSF | CC | `baselines/spannedCC/main` |
| RES | SCC | `baselines/spannedSCC/main` |
| MCTS | k-core | `baselines/kcore/MCTS-Project/mcts_kcoreq` |
| DOTTT | TTC | `baselines/ettc/ettc` |
| Kairos | BFS, CC, k-core | `baselines/kairos/tgdb/build/apps/` |

### AM-tree, POEC, and TGLib

These baselines are built automatically through the main CMake
configuration of ParTG. No additional compilation is required after
building the main project.

They can also be built individually:

```bash
cmake --build build --parallel 4 --target \
    am_tree_pc_timestamp \
    am_tree_pc_interval \
    oec_pc \
    run_tglib_ea
```

### TSF and RES

TSF and RES are provided as Git submodules under
[`baselines/spannedCC/`](../baselines/spannedCC/) and
[`baselines/spannedSCC/`](../baselines/spannedSCC/), respectively.

Compile both baselines:

```bash
make -C baselines/spannedCC -B -j4
make -C baselines/spannedSCC -B -j4
```

The generated executables are:

- `baselines/spannedCC/main`
- `baselines/spannedSCC/main`

TSF is also used in the sensitivity experiments on timestamp-based graphs.

### MCTS

The MCTS baseline requires two executables:

- `phc`: constructs the PHC-index required by MCTS.
- `mcts_kcoreq`: constructs the MCTS-index from the PHC-index and executes
  the specified k-core queries.

Compile both executables:

```bash
(
    cd baselines/kcore/MCTS-Project

    g++ -O3 -std=c++17 Code/phc.cpp -o phc
    g++ -O3 -std=c++17 Code/mcts_kcoreq.cpp -o mcts_kcoreq
)
```

The experiment script handles index construction and query execution
automatically. The PHC-index does not need to be constructed manually.

### DOTTT

The DOTTT implementation is located in
[`baselines/ettc/`](../baselines/ettc/), where ETTC refers to
exact temporal triangle counting.

Compile the baseline:

```bash
make -C baselines/ettc -B -j4
```

The generated executable is:

```text
baselines/ettc/ettc
```

### Kairos

Kairos requires a separate compilation environment with OpenCilk
and additional external dependencies.

The main dependencies include:

- OpenCilk with OpenMP support
- Boost 1.74 or newer
- jemalloc and NUMA development libraries
- Protocol Buffers and gRPC
- Autoconf, Automake, and Libtool

Refer to the [Kairos README](../baselines/kairos/tgdb/README.md)
for detailed dependency installation instructions.

The provided release build script is configured for OpenCilk 3:

```text
baselines/kairos/tgdb/scripts/build_release.sh
```

Before compilation, activate the environment containing the required
dependencies and check the compiler and dependency paths in the build
script and `baselines/kairos/tgdb/src/CMakeLists.txt`.

The default OpenCilk installation path is `/opt/opencilk-3`.
Adjust this path and the include and library paths to match your
local environment. Some external dependencies are downloaded through
Git during compilation.

Build Kairos:

```bash
(
    cd baselines/kairos/tgdb
    bash scripts/build_release.sh
)
```

The following executables are required by our experiments:

| Executable | Purpose |
| --- | --- |
| `bfs_cover` | BFS on interval-based graphs |
| `cc_cover` | CC on interval-based graphs |
| `kcore_cover` | k-core decomposition on interval-based graphs |
| `index_size` | Index construction and memory measurements |

All four executables are located under:

```text
baselines/kairos/tgdb/build/apps/
```

Ensure that the required shared libraries are available at runtime.
If dependencies are installed through Conda, set:

```bash
export LD_LIBRARY_PATH="$CONDA_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
```

Kairos reads the converted Ligra graph files generated automatically
by the dataset preparation scripts.

## Additional Experiment Preparation

### Temporal Triangle Counting

The DOTTT and ParTG temporal triangle counting experiments share
the same `ttc_query.txt` file for each dataset.

The DOTTT experiment script automatically generates this file using
the following temporal span:

```text
delta = floor((max_timestamp - min_timestamp) / 10)
```

Run the DOTTT experiment before the corresponding ParTG TTC experiment,
or ensure that the required `ttc_query.txt` files have already been
generated.

### Sensitivity Experiments

The sensitivity experiments require additional interval graph variants
for StackOverflow and BTC-Stream.

Generate these variants after preparing the original datasets:

```bash
bash datasets/stackoverflow/generate_sensitivity_variants.sh
bash datasets/btc-stream/generate_sensitivity_variants.sh
```

The TSF and Kairos executables must also be available for the sensitivity
experiments.

## Running Experiments

### Overall Performance

Run the scripts under [`overall/`](overall/) from that directory:

```bash
cd experiments/overall
```

For example, to compare ParTG and TSF on connected components:

```bash
bash timestamp_ours_cc.sh
bash timestamp_tsf_cc.sh
```

The baseline experiment scripts are listed below.

| Baseline | Script |
| --- | --- |
| AM-tree | `amtree_pc.sh` |
| POEC | `timestamp_oec_pc.sh` |
| TSF | `timestamp_tsf_cc.sh` |
| RES | `timestamp_res_scc.sh` |
| MCTS | `timestamp_mcts_kcoreq.sh` |
| TGLib | `timestamp_tglib_ea.sh` |
| DOTTT | `timestamp_ettc_ttc.sh` |
| Kairos | `interval_kairos.sh` |
| Kairos (index size) | `index_size_kairos.sh` |

Review the dataset selections, graph types, and experimental parameters
in each script before running the full evaluation.

### Comparison with Static Graph Algorithms

The scripts under [`compare_with_static/`](compare_with_static/)
measure the runtime overhead of temporal graph analytics relative
to static graph execution.

Some scripts process logs generated by the overall performance
experiments. Complete the corresponding overall experiments first.

### Scalability

From the repository root:

```bash
cd experiments/scalability
bash run.sh
```

The thread counts, datasets, and applications are configured in the
script. Adjust the thread counts according to the available hardware.

The script writes detailed measurements and speedup summaries to
`log/scalability/`.

### Sensitivity

From the repository root:

```bash
cd experiments/sensitivity
bash run_cc.sh
```

The script evaluates connected components on StackOverflow and
BTC-Stream with different query window sizes and edge durations.

The results are stored in `log/sensitivity_cc/`, including a CSV
summary for plotting.

## Experimental Results

Experiment logs and result files are generated in the corresponding
experiment directories, typically under `log/`.

The full evaluation may take several hours or longer, depending on
the available hardware, graph sizes, and baseline preprocessing costs.