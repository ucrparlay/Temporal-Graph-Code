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

METRICS = [
    "online_interval_bfs_s",
    "online_hybrid_bfs_s",
    "online_hybrid_flattened_bfs_s",
    "online_bruteforce_bfs_s",
    "static_bfs_on_csr_s",
]

LINE_RE = re.compile(r"^([A-Za-z0-9_]+)=([0-9.eE+-]+)\s*$")


def run_once_dataset(
    bin_path: str,
    dataset_path: Path,
    args_fixed: dict,
    threads: int,
    out_dir: Path,
) -> dict:
    cmd = [bin_path]

    # fixed params
    for k, v in args_fixed.items():
        if v is None:
            continue
        if isinstance(v, bool):
            cmd.append(f"--{k}={'true' if v else 'false'}")
        else:
            cmd.append(f"--{k}={v}")


    cmd.append(f"--dataset_tsv={str(dataset_path)}")

    # force baselines needed for plotting 
    cmd.append("--run_online_bruteforce=true")
    cmd.append("--run_bruteforce_snapshot=true")
    if "hybrid_degree_threshold" not in args_fixed:
        cmd.append("--hybrid_degree_threshold=256")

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
    log_path = out_dir / f"log_{safe_name}.txt"
    log_path.write_text(out_text, encoding="utf-8", errors="ignore")

    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}) for dataset={dataset_path}\n"
            f"cmd: {' '.join(cmd)}\n"
            f"See log: {log_path}"
        )

    parsed = {}
    for line in out_text.splitlines():
        m = LINE_RE.match(line.strip())
        if m:
            parsed[m.group(1)] = float(m.group(2))

    row = {"dataset": safe_name, "dataset_path": str(dataset_path)}
    missing = []
    for key in METRICS:
        if key in parsed:
            row[key] = parsed[key]
        else:
            row[key] = np.nan
            missing.append(key)

    # sanity / meta
    for k in ["build_graph_s", "q", "n", "m", "tmax"]:
        if k in parsed:
            row[k] = parsed[k]

    if missing:
        print(
            f"[warn] dataset={safe_name}: missing metrics {missing}. "
            f"Check {log_path}",
            file=sys.stderr,
        )

    return row


def plot_grouped_bars(df: pd.DataFrame, out_path: Path, normalize: bool):
  
    datasets = df["dataset"].tolist()
    x = np.arange(len(datasets), dtype=float)


    k = len(METRICS)
    width = 0.8 / k

    plt.figure(figsize=(max(10, 1.2 * len(datasets)), 5))

    base = df["static_bfs_on_csr_s"].to_numpy(dtype=float)
    for i, metric in enumerate(METRICS):
        y = df[metric].to_numpy(dtype=float)

        if normalize:
            # normalize vs static per-dataset
            y = np.divide(
                y, base,
                out=np.full_like(y, np.nan, dtype=float),
                where=(base != 0),
            )

        xpos = x - 0.4 + (i + 0.5) * width
        plt.bar(xpos, y, width=width, label=metric)

    plt.xticks(x, datasets, rotation=30, ha="right")
    plt.ylabel("normalized (vs static_bfs_on_csr_s)" if normalize else "time (s)")
    plt.title("BFS baselines across datasets" + (" (normalized)" if normalize else ""))
    plt.grid(True, axis="y", linestyle="--", linewidth=0.5)
    plt.legend()
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=str, default="./interval_graph_bfs",
                    help="path to interval_graph_bfs binary")
    ap.add_argument("--dataset_dir", type=str, default="../../dataset",
                    help="dataset directory (under repo root)")
    ap.add_argument("--out", type=str, default="bar_datasets_out",
                    help="output directory for logs/csv/plot")
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--q", type=int, default=25, help="number of time points")
    ap.add_argument("--pred", type=str, default="none",
                    help="none|even_v|even_info|v_lt_half")
    ap.add_argument("--hybrid_degree_threshold", type=int, default=256)
    ap.add_argument("--normalize", action="store_true", default=True,
                    help="normalize each metric by static_bfs_on_csr_s per dataset")
    ap.add_argument("--datasets", type=str, default="",
                    help="comma-separated dataset .bin basenames under dataset_dir; "
                         "empty = use placeholder list in code")
    args = ap.parse_args()

    bin_path = str(Path(args.bin).resolve())
    if not Path(bin_path).exists():
        raise FileNotFoundError(f"Binary not found: {bin_path}")

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    dataset_dir = Path(args.dataset_dir)
    if not dataset_dir.exists():
        raise FileNotFoundError(f"dataset_dir not found: {dataset_dir.resolve()}")


    #   1) --datasets=a.bin,b.bin,c.bin
    if args.datasets.strip():
        ds_list = [s.strip() for s in args.datasets.split(",") if s.strip()]
    else:
        ds_list = [
           # "antarctica.bin",
           # "central-america.bin",
           # "australia-oceania.bin",
          #  "south-america.bin",
          #  "antarctica.iv.tsv",
             "wikipedia.iv.tsv",
             "sx-stackoverflow0.1.iv.tsv",
             "sx-stackoverflow1.iv.tsv", 
            "sx-stackoverflow0.5.iv.tsv",
            # "yyy.bin",
        ]

    if not ds_list:
        raise RuntimeError(
            "No datasets specified. Use --datasets=a.bin,b.bin or edit ds_list placeholder."
        )

    ds_paths = []
    for name in ds_list:
        p = (dataset_dir / name).resolve()
        if not p.exists():
            raise FileNotFoundError(f"dataset file not found: {p}")
        ds_paths.append(p)

    fixed = dict(
        q=args.q,
        pred=args.pred,
        hybrid_degree_threshold=args.hybrid_degree_threshold,
    )

    rows = []
    for p in ds_paths:
        print(f"[run] dataset={p.name}")
        row = run_once_dataset(
            bin_path=bin_path,
            dataset_path=p,
            args_fixed=fixed,
            threads=args.threads,
            out_dir=out_dir,
        )
        rows.append(row)

    df = pd.DataFrame(rows)
    csv_path = out_dir / "datasets_bar.csv"
    df.to_csv(csv_path, index=False)

    # plot
    fig_path = out_dir / ("datasets_bar_norm.png" if args.normalize else "datasets_bar.png")
    plot_grouped_bars(df, fig_path, normalize=args.normalize)

    print(f"[done] CSV:  {csv_path}")
    print(f"[done] Plot: {fig_path}")
    cols = ["dataset"] + METRICS
    print(df[cols])


if __name__ == "__main__":
    main()
