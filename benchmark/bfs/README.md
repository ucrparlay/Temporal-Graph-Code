# Interval Graph BFS Benchmark

This project implements several interval-graph BFS variants under a
unified **BFSCore** abstraction.

## Overview

The core idea is to factor the BFS traversal logic into reusable
routines in **`bfs.h`**.\
All BFS implementations reuse the same BFS engine (`BFSCore`) and only
need to implement the **neighbor-access interface**.

This means different BFS variants only need to define:

-   how to enumerate neighbors online
-   how to count valid neighbors
-   how to materialize valid neighbors into an output buffer

The traversal logic itself is shared.

This design allows different interval-graph BFS implementations to be
compared while reusing the same traversal framework.

Typical implementations include:

-   brute-force adjacency scanning
-   interval-tree stabbing queries
-   hybrid approaches
-   flattened/materialized neighbor generation

Adding a new BFS method typically only requires implementing the
corresponding interface around `BFSCore`.

------------------------------------------------------------------------

# Build

Enter the build directory:

cd build

Then run:

cmake .. make -j

------------------------------------------------------------------------

# Data preprocessing

Before running benchmarks, convert the dynamic graph `.bin` file into
interval TSV format.

Example using the Wikipedia dataset:

./bin2intervals\
--in=../../dataset/wikipedia.bin\
--out=../../dataset/wikipedia.iv.tsv\
--shuffle=false\
--max_updates=-1

This generates:

../../dataset/wikipedia.iv.tsv

------------------------------------------------------------------------

# Running the benchmark

After building, enter the benchmark directory:

cd benchmark

Copy the benchmark script:

cp ../../benchmark/bfs/test_bfs2.py .

Run the benchmark:

PARLAY_NUM_THREADS=8 python test_bfs2.py

------------------------------------------------------------------------

# Output

Benchmark results will appear in:

bar_datasets_out

By default the script runs experiments on the **wikipedia** dataset.

If you want to test additional datasets, modify the dataset list inside:

test_bfs2.py

------------------------------------------------------------------------

# Notes

The benchmark runs:

-   multiple baselines
-   100 query timestamps per experiment

As a result the full benchmark may take a **long time** to complete.

If you only want a quick sanity check, you can modify `test_bfs2.py` to:

-   reduce the number of datasets
-   reduce the number of queries
-   disable some baselines

------------------------------------------------------------------------

# Typical workflow

cd build

cmake .. make -j

./bin2intervals\
--in=../../dataset/wikipedia.bin\
--out=../../dataset/wikipedia.iv.tsv\
--shuffle=false\
--max_updates=-1

cd benchmark cp ../../benchmark/bfs/test_bfs2.py .

PARLAY_NUM_THREADS=8 python test_datasets.py

Results will be written to:

bar_datasets_out
