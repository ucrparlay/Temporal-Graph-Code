# Reproducing the VLDB 2026 Temporal Connectivity Experiment Setting

This document describes how to prepare datasets and run temporal connected-component experiments in our temporal graph framework under a setting similar to the one used in:

> *Efficiently Querying Connected Components in Large Temporal Graphs via Scalable and Maintainable Indices*, VLDB 2026.

The input temporal graph is assumed to be a text file where each line contains three fields:

```text
u v timestamp
```

where `u` and `v` are vertex ids, and `timestamp` is the time associated with the edge.

## 1. Timestamp Preprocessing

For some large temporal graphs, such as Amazon-style datasets, the original timestamps may need to be grouped by month and then discretized. After compilation, this can be done using:

```bash
./convert_to_month \
  <input_txt_graph> \
  <output_month_graph>
```

For example:

```bash
./convert_to_month \
  <DATA_DIR>/<graph>.txt \
  <DATA_DIR>/<graph>
```

Both the input and output files use the same text format:

```text
u v timestamp
```

The output timestamps are discretized at the month level.

## 2. Converting the Graph to Binary Format

Our framework reads graphs in binary format for benchmarking. Therefore, after timestamp preprocessing, the text graph should be converted to `.bin`.

The conversion tools also generate 100 temporal query intervals following the same style of experimental queries used in the VLDB 2026 paper.

### Directed Graph Conversion

For directed temporal graphs, use:

```bash
./convert_to_bin_direct \
  <input_text_graph> \
  <output_bin_graph> \
  <output_query_file>
```

Example:

```bash
./convert_to_bin_direct \
  <DATA_DIR>/<graph> \
  <DATA_DIR>/<graph>.bin \
  <DATA_DIR>/<graph>.query
```

### Undirected Graph Conversion

For undirected temporal graphs, use:

```bash
./convert_to_bin \
  <input_text_graph> \
  <output_bin_graph> \
  <output_query_file>
```

Example:

```bash
./convert_to_bin \
  <DATA_DIR>/<graph> \
  <DATA_DIR>/<graph>.bin \
  <DATA_DIR>/<graph>.query
```

The generated query file contains 100 temporal queries.

## 3. Running Temporal Connected Components

To evaluate temporal connected components on an undirected temporal graph, run:

```bash
./run_cc \
  --graph_type=timestamp \
  --graph_name=<graph_name> \
  --input=<DATA_DIR>/<graph>.bin \
  --format=bin \
  --query_file=<DATA_DIR>/<graph>.query \
  --rounds=1 \
  --warmup_rounds=0 \
  --bidirectional=true \
  --modes=temporal
```

Here, `--bidirectional=true` is used because connected components are computed over undirected connectivity.

## 4. Running Temporal Strongly Connected Components

To evaluate temporal strongly connected components on a directed temporal graph, run:

```bash
./run_scc \
  --graph_type=timestamp \
  --graph_name=<graph_name> \
  --input=<DATA_DIR>/<graph>.bin \
  --format=bin \
  --query_file=<DATA_DIR>/<graph>.query \
  --rounds=1 \
  --warmup_rounds=0 \
  --bidirectional=false \
  --modes=temporal
```

Here, `--bidirectional=false` is used because SCC is evaluated over directed connectivity.

## Notes

* The original text graph and the month-discretized graph both use the format `u v timestamp`.
* The binary conversion step is required before running benchmarks in this framework.
* The conversion tools automatically generate 100 temporal queries.
* Use `convert_to_bin_direct` for directed graphs and `convert_to_bin` for undirected graphs.
* Use `run_cc` for connected components and `run_scc` for strongly connected components.
