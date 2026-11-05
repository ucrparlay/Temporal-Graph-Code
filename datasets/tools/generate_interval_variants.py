#!/usr/bin/env python3
import argparse
import os
from contextlib import ExitStack
from pathlib import Path

import numpy as np
import pandas as pd

RATIOS = {"0.8": 8, "0.4": 4, "0.2": 2, "0.1": 1}


def read_chunks(path, chunk_rows, time_only=False):
    opts = dict(
        sep=r"\s+",
        header=None,
        dtype=np.int64,
        chunksize=chunk_rows,
        na_filter=False,
        engine="c",
        comment="#",
    )
    if time_only:
        opts["usecols"] = [2]
    return pd.read_csv(path, **opts)


def scan_max_time(path, chunk_rows):
    result = None
    for chunk in read_chunks(path, chunk_rows, time_only=True):
        maximum = int(chunk.iloc[:, 0].max())
        result = maximum if result is None else max(result, maximum)

    if result is None:
        raise ValueError(f"Empty input graph: {path}")
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("timestamp_txt", type=Path)
    parser.add_argument("--out-dir", type=Path)
    parser.add_argument("--chunk-rows", type=int, default=1_000_000)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--max-time", type=int)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()

    if args.chunk_rows <= 0:
        parser.error("--chunk-rows must be positive")

    out_dir = args.out_dir or args.timestamp_txt.parent
    out_dir.mkdir(parents=True, exist_ok=True)

    outputs = {
        r: out_dir / f"interval{r}.txt"
        for r in RATIOS
    }

    pending = {
        r: p for r, p in outputs.items()
        if args.force or not (p.exists() and p.stat().st_size > 0)
    }

    if not pending:
        print("[Skip] All interval variants exist", flush=True)
        return

    max_time = args.max_time
    if max_time is None:
        print("[Scan] Finding maximum timestamp...", flush=True)
        max_time = scan_max_time(args.timestamp_txt, args.chunk_rows)

    print(
        f"[Info] T_max={max_time}; generating {', '.join(pending)}",
        flush=True,
    )

    rng = np.random.default_rng(args.seed)
    partials = {
        r: p.with_name(p.name + ".partial")
        for r, p in pending.items()
    }

    rows = 0

    with ExitStack() as stack:
        handles = {
            r: stack.enter_context(
                open(tmp, "w", buffering=8 * 1024 * 1024)
            )
            for r, tmp in partials.items()
        }

        for chunk in read_chunks(args.timestamp_txt, args.chunk_rows):
            if chunk.shape[1] != 3:
                raise ValueError(
                    "timestamp.txt must have 3 columns: src dst timestamp"
                )

            src = chunk.iloc[:, 0].to_numpy(copy=False)
            dst = chunk.iloc[:, 1].to_numpy(copy=False)
            start = chunk.iloc[:, 2].to_numpy(copy=False)

            if np.any(start > max_time):
                raise ValueError(
                    "--max-time is smaller than some input timestamps"
                )

            remaining = max_time - start

            # Shared random quantiles across all ratios.
            quantile = rng.random(len(chunk))

            out = pd.DataFrame({
                "src": src,
                "dst": dst,
                "start": start,
            })

            for ratio, handle in handles.items():
                max_duration = (
                    remaining * RATIOS[ratio] // 10
                )

                duration = np.floor(
                    quantile * (max_duration + 1)
                ).astype(np.int64)

                out["end"] = start + duration

                out.to_csv(
                    handle,
                    sep=" ",
                    index=False,
                    header=False,
                )

            rows += len(chunk)

            if rows % (10 * args.chunk_rows) == 0:
                print(
                    f"[Progress] {rows:,} edges",
                    flush=True,
                )

    for ratio, dest in pending.items():
        os.replace(partials[ratio], dest)
        print(f"[Done] {dest}", flush=True)

    print(f"[Done] {rows:,} edges per variant", flush=True)


if __name__ == "__main__":
    main()