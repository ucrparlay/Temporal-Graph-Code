# Dataset Preparation

This directory provides scripts for downloading and preparing the eight
temporal graphs used in our experiments. Each script generates the graph
representations and query workloads required by our framework and the
corresponding baselines.

The [`tools/`](tools/) directory contains shared utilities for graph format
conversion, timestamp discretization, and query generation. These utilities
are automatically invoked by the dataset preparation scripts.

All commands below should be executed from the repository root.

## Requirements

Dataset preparation requires Bash, Python 3, g++ with C++17 support,
wget, gzip, unzip, and standard Linux command-line utilities.

Install the required Python dependencies:

```bash
python3 -m pip install -r datasets/requirements.txt
```

Set the directory for storing downloaded and generated datasets:

```bash
export DATASET_DIR=/path/to/datasets
```

Ensure that the directory has sufficient storage for the original graphs,
intermediate files, and generated graph representations.

## Preparing Datasets

The following table lists the supported datasets, their corresponding
directory names, and download sources.

| Dataset | Directory | Download Source |
| --- | --- | --- |
| Flickr-Growth | `growth` | GraphTide |
| YouTube-Growth | `youtube` | GraphTide |
| StackOverflow | `stackoverflow` | SNAP |
| Reddit-Reply | `reddit` | Google Drive |
| BTC-Stream | `btc-stream` | GraphTide |
| Bitcoin | `bitcoin` | Google Drive |
| Wikipedia | `wikipedia` | GraphTide |
| Reference | `reference` | GraphTide |

To prepare an individual dataset, run its corresponding preparation script.
For example, to prepare Flickr-Growth:

```bash
bash datasets/growth/prepare.sh
```

To prepare all eight datasets:

```bash
for dataset in growth youtube stackoverflow reddit \
               btc-stream bitcoin wikipedia reference; do
    bash "datasets/$dataset/prepare.sh" || break
done
```

**Note:** Preparing all eight datasets may take several hours due to
the large size of some graphs. The actual preparation time depends on
network bandwidth, disk I/O performance, and available computational
resources.

Each script stores its outputs under `$DATASET_DIR/<dataset>/`.
Most preparation steps skip existing output files, allowing interrupted
preparation to resume. Remove incomplete or outdated outputs before
regenerating them.

## Generated Files

Each prepared dataset contains the following main files.

| File | Description |
| --- | --- |
| `timestamp.txt` | Timestamp-based graph in text format |
| `timestamp.bin` | Timestamp-based graph in binary format |
| `interval.txt` | Interval-based graph in text format |
| `interval.bin` | Interval-based graph in binary format |
| `timestamp_query.txt` | 20 time-window queries |
| `interval_query.txt` | 20 point-in-time queries |
| `sources.txt` | 10 source vertices for traversal algorithms |
| `kcore_k.txt` | 10 k values for historical k-core queries |
| `pc_pairs.txt` | 10,000 vertex pairs for pairwise connectivity queries |
| `interval.txt.snap.ligra` | Directed graph input for Kairos |
| `interval.txt.snap.ligra.symmetric` | Symmetric graph input for Kairos |

The text graph formats contain one edge per line:

- Timestamp-based graphs: `source destination timestamp`
- Interval-based graphs: `source destination start_time end_time`

The preparation scripts automatically compile the Kairos graph converter
when necessary.

## Sensitivity Experiments

Additional interval graph variants are required for the sensitivity
experiments on StackOverflow and BTC-Stream.

After preparing the corresponding datasets, run:

```bash
bash datasets/stackoverflow/generate_sensitivity_variants.sh
bash datasets/btc-stream/generate_sensitivity_variants.sh
```

These scripts generate interval graph variants using ratios of
0.1, 0.2, 0.4, and 0.8.

## Running Experiments

After preparing the datasets, keep `DATASET_DIR` set and follow the
instructions in the [experiments directory](../experiments/).