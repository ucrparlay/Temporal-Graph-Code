#!/usr/bin/env python3
# -*- coding: utf-8 -*-

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

import numpy as np
import pandas as pd
import matplotlib.pyplot as plt

# We only care about this metric for thread scaling
METRIC = "online_hybrid_bfs_s"
LINE_RE = re.compile(r"^([A-Za-z0-9_]+)=([0-9.eE+-]+)\s*$")


def run_once(
    bin_path: str,
    dataset_path: Path,
    args_fixed: dict,
    threads: int,
    out_dir: Path,
) -> dict:
    cmd = [bin_path]

    # fixed params (gflags style)
    for k, v in args_fixed.items():
        if v is None:
            continue
        if isinstance(v, bool):
            cmd.append(f"--{k}={'true' if v else 'false'}")
        else:
            cmd.append(f"--{k}={v}")

    cmd.append(f"--dataset_tsv={str(dataset_path)}")

    # Ensure hybrid is enabled
    if "hybrid_degree_threshold" not in args_fixed:
        cmd.append("--hybrid_degree_threshold=256")

    # Optionally disable other baselines to reduce noise; hybrid will still run.
    # (You can remove these lines if you want everything printed.)
    cmd.append("--run_online_bruteforce=false")
    cmd.append("--run_bruteforce_snapshot=false")
    cmd.append("--run_online_hybrid_flattened=false")

    env = os.environ.copy()
    env["PARLAY_NUM_THREADS"] = str(threads)
    env["OMP_NUM_THREADS"] = str(threads)
    env["MKL_NUM_THREADS"] = str(threads)
    env["OPENBLAS_NUM_THREADS"] = str(threads)
    env["NUMEXPR_NUM_THREADS"] = str(threads)

    proc = subprocess.run(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        env=env,
        check=False,
    )
    out_text = proc.stdout

    # Save log
    safe_name = dataset_path.stem
    log_path = out_dir / f"log_{safe_name}_T{threads}.txt"
    log_path.write_text(out_text, encoding="utf-8", errors="ignore")

    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}) threads={threads} dataset={dataset_path}\n"
            f"cmd: {' '.join(cmd)}\n"
            f"See log: {log_path}"
        )

    parsed = {}
    for line in out_text.splitlines():
        m = LINE_RE.match(line.strip())
        if m:
            parsed[m.group(1)] = float(m.group(2))

    row = {
        "dataset": dataset_path.name,
        "dataset_path": str(dataset_path),
        "threads": threads,
        METRIC: parsed.get(METRIC, np.nan),
        "q": parsed.get("q", np.nan),
    }

    if np.isnan(row[METRIC]):
        print(
            f"[warn] missing {METRIC} at threads={threads}. Check {log_path}",
            file=sys.stderr,
        )

    return row


def plot_thread_scaling(df: pd.DataFrame, out_path: Path, metric: str):
    df = df.sort_values("threads").reset_index(drop=True)

    threads = df["threads"].to_numpy(dtype=int)
    y = df[metric].to_numpy(dtype=float)

    # speedup vs 1 thread
    base = y[0] if len(y) > 0 else np.nan
    speedup = np.divide(
        base, y,
        out=np.full_like(y, np.nan, dtype=float),
        where=(y != 0) & np.isfinite(y) & np.isfinite(base),
    )

    plt.figure(figsize=(8, 4.8))
    plt.plot(threads, speedup, marker="o")
    plt.xticks(threads)
    plt.xlabel("PARLAY_NUM_THREADS")
    plt.ylabel(f"speedup (vs {threads[0]} thread)")
    plt.title(f"Thread scaling: {metric}")
    plt.grid(True, linestyle="--", linewidth=0.5)
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=str, default="./interval_graph_bfs",
                    help="path to interval_graph_bfs binary")
    ap.add_argument("--dataset_dir", type=str, default="../../dataset",
                    help="dataset directory")
    ap.add_argument("--dataset", type=str, default="wikipedia.iv.tsv",
                    help="single dataset file under dataset_dir (tsv or bin depending on your build)")
    ap.add_argument("--out", type=str, default="thread_scaling_out",
                    help="output directory for logs/csv/plot")
    ap.add_argument("--q", type=int, default=25, help="number of time points")
    ap.add_argument("--pred", type=str, default="none",
                    help="none|even_v|even_w|v_lt_half")
    ap.add_argument("--hybrid_degree_threshold", type=int, default=256)
    ap.add_argument("--threads", type=str, default="32,16,8,4,2,1",
                    help="comma-separated thread counts to test (default: 1,2,4,8,16,32)")
    args = ap.parse_args()

    bin_path = str(Path(args.bin).resolve())
    if not Path(bin_path).exists():
        raise FileNotFoundError(f"Binary not found: {bin_path}")

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    dataset_dir = Path(args.dataset_dir)
    dataset_path = (dataset_dir / args.dataset).resolve()
    if not dataset_path.exists():
        raise FileNotFoundError(f"dataset file not found: {dataset_path}")

    thread_list = [int(x.strip()) for x in args.threads.split(",") if x.strip()]
    if not thread_list:
        raise ValueError("No threads specified. Use --threads=1,2,4,8,16")

    fixed = dict(
        q=args.q,
        pred=args.pred,
        hybrid_degree_threshold=args.hybrid_degree_threshold,
    )

    rows = []
    for t in thread_list:
        print(f"[run] threads={t} dataset={dataset_path.name}")
        rows.append(
            run_once(
                bin_path=bin_path,
                dataset_path=dataset_path,
                args_fixed=fixed,
                threads=t,
                out_dir=out_dir,
            )
        )

    df = pd.DataFrame(rows).sort_values("threads")
    csv_path = out_dir / "thread_scaling.csv"
    df.to_csv(csv_path, index=False)

    fig_path = out_dir / "thread_scaling_speedup.png"
    plot_thread_scaling(df, fig_path, METRIC)

    print(f"[done] CSV:  {csv_path}")
    print(f"[done] Plot: {fig_path}")
    print(df[["threads", METRIC]])


if __name__ == "__main__":
    main()