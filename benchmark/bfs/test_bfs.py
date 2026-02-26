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
   # "online_bruteforce_bfs_s",
    "online_hybrid_flattened_bfs_s",
    "static_bfs_on_csr_s",
]

LINE_RE = re.compile(r"^([A-Za-z0-9_]+)=([0-9.eE+-]+)\s*$")


def gen_max_len_points(start: int, end: int, n_points: int) -> list[int]:
    """
    Exponential sampling (logspace) from start to end.
    - Round to int
    - Deduplicate
    - Always include endpoints
    """
    assert start > 0 and end > start
    raw = np.logspace(np.log10(start), np.log10(end), num=n_points)
    pts = sorted(set(int(round(x)) for x in raw))
    if pts[0] != start:
        pts = [start] + pts
    if pts[-1] != end:
        pts = pts + [end]
    # Ensure monotone strictly increasing
    pts2 = []
    for x in pts:
        if not pts2 or x > pts2[-1]:
            pts2.append(x)
    return pts2


def run_once(
    bin_path: str,
    max_len: int,
    args_fixed: dict,
    threads: int,
    out_dir: Path,
) -> dict:
    cmd = [bin_path]

    # fixed params
    for k, v in args_fixed.items():
        if isinstance(v, bool):
            cmd.append(f"--{k}={'true' if v else 'false'}")
        else:
            cmd.append(f"--{k}={v}")

    # variable
    cmd.append(f"--max_len={max_len}")

    # force baselines needed for plotting
    cmd.append("--run_online_bruteforce=true")
    # keep brute snapshot baseline on (in-memory) so static BFS metric exists anyway
    #cmd.append("--run_bruteforce_snapshot=true")
    # enable hybrid online bfs (so avg_online_hybrid_bfs_s is present)
    if "hybrid_degree_threshold" not in args_fixed:
        cmd.append("--hybrid_degree_threshold=256")

    env = os.environ.copy()
    # Parlay thread control (your runs used PARLAY_NUM_THREADS)
    env["PARLAY_NUM_THREADS"] = str(threads)
    # Avoid oversubscription from BLAS/OpenMP (safe even if unused)
    env["OMP_NUM_THREADS"] = str(threads)
    env["MKL_NUM_THREADS"] = str(threads)
    env["OPENBLAS_NUM_THREADS"] = str(threads)
    env["NUMEXPR_NUM_THREADS"] = str(threads)

    # Run and capture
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
    log_path = out_dir / f"log_maxlen_{max_len}.txt"
    log_path.write_text(out_text, encoding="utf-8", errors="ignore")

    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}) for max_len={max_len}\n"
            f"cmd: {' '.join(cmd)}\n"
            f"See log: {log_path}"
        )

    # Parse key=value lines
    parsed = {}
    for line in out_text.splitlines():
        m = LINE_RE.match(line.strip())
        if m:
            parsed[m.group(1)] = float(m.group(2))

    # Make sure required metrics exist
    row = {"max_len": max_len}
    missing = []
    for key in METRICS:
        if key in parsed:
            row[key] = parsed[key]
        else:
            missing.append(key)
            row[key] = np.nan

    # Include some sanity fields (optional)
    for k in ["build_graph_s", "q", "n", "m", "tmax"]:
        if k in parsed:
            row[k] = parsed[k]

    if missing:
        print(
            f"[warn] max_len={max_len}: missing metrics {missing}. "
            f"Check {log_path}",
            file=sys.stderr,
        )

    return row


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=str, default="./interval_graph_bfs",
                    help="path to interval_graph_bfs binary")
    ap.add_argument("--out", type=str, default="sweep_max_len_out",
                    help="output directory for logs/csv/plot")
    ap.add_argument("--threads", type=int, default=8,
                    help="PARLAY/OMP/MKL/OPENBLAS/NUMEXPR threads")
    ap.add_argument("--q", type=int, default=100, help="number of time points")
    ap.add_argument("--n", type=int, default=200000)
    ap.add_argument("--m", type=int, default=10000000)
    ap.add_argument("--tmax", type=int, default=200000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--hot_vertex", type=int, default=0)
    ap.add_argument("--hot_frac", type=float, default=0.3)
    ap.add_argument("--bidirectional", action="store_true", default=True,
                    help="use undirected snapshots (default true)")
    ap.add_argument("--pred", type=str, default="none",
                    help="none|even_v|even_info|v_lt_half")
    ap.add_argument("--hybrid_degree_threshold", type=int, default=256,
                    help="threshold for ONLINE hybrid BFS")
    ap.add_argument("--min_len", type=int, default=20)
    ap.add_argument("--max_len", type=int, default=80000)
    ap.add_argument("--points", type=int, default=10,
                    help="number of logspace points (endpoints included)")
    args = ap.parse_args()

    bin_path = str(Path(args.bin).resolve())
    if not Path(bin_path).exists():
        raise FileNotFoundError(f"Binary not found: {bin_path}")

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    max_lens = gen_max_len_points(args.min_len, args.max_len, args.points)

    fixed = dict(
        q=args.q,
        n=args.n,
        m=args.m,
        tmax=args.tmax,
        seed=args.seed,
        hot_vertex=args.hot_vertex,
        hot_frac=args.hot_frac,
        bidirectional=args.bidirectional,
        pred=args.pred,
        hybrid_degree_threshold=args.hybrid_degree_threshold,
    )

    rows = []
    print(f"[info] max_len points ({len(max_lens)}): {max_lens}")
    for ml in max_lens:
        print(f"[run] max_len={ml}")
        row = run_once(
            bin_path=bin_path,
            max_len=ml,
            args_fixed=fixed,
            threads=args.threads,
            out_dir=out_dir,
        )
        rows.append(row)

    df = pd.DataFrame(rows).sort_values("max_len").reset_index(drop=True)
    csv_path = out_dir / "sweep_max_len.csv"
    df.to_csv(csv_path, index=False)

    # Plot
    plt.figure()
    x = df["max_len"].to_numpy()

    base = df["static_bfs_on_csr_s"].to_numpy()

    for key in METRICS:
        y = df[key].to_numpy()
        # normalize by static_bfs_on_csr_s (row-wise)
        y_norm = np.divide(y, base, out=np.full_like(y, np.nan, dtype=float), where=(base != 0))
        plt.plot(x, y_norm, marker="o", label=key)

    plt.xscale("log")
    plt.yscale("linear")
    plt.xlabel("max_len (log scale)")
    plt.ylabel("normalized (vs static_bfs_on_csr_s)")
    plt.title("BFS time vs max_len (fixed other params)")
    plt.grid(True, which="both", linestyle="--", linewidth=0.5)
    plt.legend()

    fig_path = out_dir / "sweep_max_len.png"
    plt.tight_layout()
    plt.savefig(fig_path, dpi=200)


    print(f"[done] CSV:  {csv_path}")
    print(f"[done] Plot: {fig_path}")
    print(df[["max_len"] + METRICS])


if __name__ == "__main__":
    main()


#ARLAY_NUM_THREADS=8 python3 draw.py
