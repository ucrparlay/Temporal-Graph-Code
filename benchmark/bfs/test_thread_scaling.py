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

# Metrics we want to collect
METRIC_HYBRID = "online_hybrid_bfs_s"
METRIC_STATIC = "static_bfs_on_csr_s"
METRIC_STATIC_SERIAL = "static_bfs_serial_on_csr_s"

LINE_RE = re.compile(r"^([A-Za-z0-9_]+)=([0-9.eE+-]+)\s*$")


def run_once(
    bin_path: str,
    dataset_path: Path,
    args_fixed: dict,
    threads: int,
    out_dir: Path,
    run_static_serial: bool,
) -> dict:
    cmd = [bin_path]

    for k, v in args_fixed.items():
        if v is None:
            continue
        if isinstance(v, bool):
            cmd.append(f"--{k}={'true' if v else 'false'}")
        else:
            cmd.append(f"--{k}={v}")

    suffix = dataset_path.suffix.lower()
    if suffix == ".bin":
        cmd.append(f"--dataset_bin={str(dataset_path)}")
    else:
        cmd.append(f"--dataset_tsv={str(dataset_path)}")

    if "hybrid_degree_threshold" not in args_fixed:
        cmd.append("--hybrid_degree_threshold=256")

    # keep original measurements
    cmd.append("--run_online_bruteforce=false")
    cmd.append("--run_bruteforce_snapshot=false")
    cmd.append("--run_online_hybrid_flattened=false")
    cmd.append(f"--run_static_serial={'true' if run_static_serial else 'false'}")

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

    safe_name = dataset_path.stem
    tag = "serial_on" if run_static_serial else "serial_off"
    log_path = out_dir / f"log_{safe_name}_T{threads}_{tag}.txt"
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
        METRIC_HYBRID: parsed.get(METRIC_HYBRID, np.nan),
        METRIC_STATIC: parsed.get(METRIC_STATIC, np.nan),
        METRIC_STATIC_SERIAL: parsed.get(METRIC_STATIC_SERIAL, np.nan),
        "q": parsed.get("q", np.nan),
    }

    for metric in [METRIC_HYBRID, METRIC_STATIC]:
        if np.isnan(row[metric]):
            print(
                f"[warn] missing {metric} at threads={threads}. Check {log_path}",
                file=sys.stderr,
            )

    if run_static_serial and np.isnan(row[METRIC_STATIC_SERIAL]):
        print(
            f"[warn] missing {METRIC_STATIC_SERIAL} at threads={threads}. Check {log_path}",
            file=sys.stderr,
        )

    return row


def add_speedup_column_from_baseline(
    df: pd.DataFrame,
    metric: str,
    baseline_time: float,
    out_col: str,
):
    df = df.copy()
    y = df[metric].to_numpy(dtype=float)
    if not np.isfinite(baseline_time) or baseline_time <= 0:
        df[out_col] = np.nan
        return df

    df[out_col] = np.divide(
        baseline_time,
        y,
        out=np.full_like(y, np.nan, dtype=float),
        where=(y != 0) & np.isfinite(y),
    )
    return df


def plot_vs_serial_baseline(
    df: pd.DataFrame,
    out_path: Path,
    serial_row: dict,
    hybrid_metric: str,
    static_metric: str,
    serial_metric: str,
    title: str,
):
    df = df.sort_values("threads").reset_index(drop=True)

    threads = df["threads"].to_numpy(dtype=int)
    hybrid_y = df[hybrid_metric].to_numpy(dtype=float)
    static_y = df[static_metric].to_numpy(dtype=float)

    serial_t = float(serial_row[serial_metric])
    if not np.isfinite(serial_t) or serial_t <= 0:
        raise ValueError(f"Bad serial baseline: {serial_t}")

    hybrid_speedup = np.divide(
        serial_t,
        hybrid_y,
        out=np.full_like(hybrid_y, np.nan, dtype=float),
        where=(hybrid_y != 0) & np.isfinite(hybrid_y),
    )
    static_speedup = np.divide(
        serial_t,
        static_y,
        out=np.full_like(static_y, np.nan, dtype=float),
        where=(static_y != 0) & np.isfinite(static_y),
    )

    serial_thread = int(serial_row["threads"])
    serial_speedup = 1.0

    plt.figure(figsize=(8, 4.8))
    plt.plot(threads, hybrid_speedup, marker="o", label=hybrid_metric)
    plt.plot(threads, static_speedup, marker="s", label=static_metric)
    plt.scatter([serial_thread], [serial_speedup], marker="x", s=100,
                label=serial_metric)

    plt.axhline(y=1.0, linestyle="--", linewidth=1.0)

    xticks = sorted(set(list(threads) + [serial_thread]))
    plt.xticks(xticks)
    plt.xlabel("PARLAY_NUM_THREADS")
    plt.ylabel("speedup vs 1-thread serial static BFS")
    plt.title(title)
    plt.grid(True, linestyle="--", linewidth=0.5)
    plt.legend()
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)
    plt.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=str, default="./interval_graph_bfs",
                    help="path to interval_graph_bfs binary")
    ap.add_argument("--dataset_dir", type=str, default="../../dataset",
                    help="dataset directory")
    ap.add_argument("--dataset", type=str, default="wikipedia.iv.tsv",
                    help="single dataset file under dataset_dir")
    ap.add_argument("--out", type=str, default="thread_scaling_out",
                    help="output directory for logs/csv/plot")
    ap.add_argument("--q", type=int, default=25, help="number of time points")
    ap.add_argument("--pred", type=str, default="none",
                    help="none|even_v|even_w|v_lt_half")
    ap.add_argument("--hybrid_degree_threshold", type=int, default=256)
    ap.add_argument("--threads", type=str, default="32,16,8,4,2,1",
                    help="comma-separated thread counts to test")
    ap.add_argument("--run_static_serial_once", action="store_true",
                    help="also run one extra 1-thread job to collect static_bfs_serial_on_csr_s")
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
                run_static_serial=False,
            )
        )

    df = pd.DataFrame(rows).sort_values("threads").reset_index(drop=True)

    serial_row = None
    if args.run_static_serial_once:
        print(f"[run] serial static bfs at threads=1 dataset={dataset_path.name}")
        serial_row = run_once(
            bin_path=bin_path,
            dataset_path=dataset_path,
            args_fixed=fixed,
            threads=1,
            out_dir=out_dir,
            run_static_serial=True,
        )

    csv_path = out_dir / "thread_scaling.csv"
    df.to_csv(csv_path, index=False)

    serial_csv_path = None
    combined_csv_path = None

    if serial_row is not None:
        serial_df = pd.DataFrame([serial_row])
        serial_csv_path = out_dir / "static_serial_single_thread.csv"
        serial_df.to_csv(serial_csv_path, index=False)

        serial_baseline = float(serial_row[METRIC_STATIC_SERIAL])

        df = add_speedup_column_from_baseline(
            df, METRIC_HYBRID, serial_baseline, "hybrid_speedup_vs_serial_static"
        )
        df = add_speedup_column_from_baseline(
            df, METRIC_STATIC, serial_baseline, "static_speedup_vs_serial_static"
        )

        combined_csv_path = out_dir / "thread_scaling_with_speedup_vs_serial.csv"
        df.to_csv(combined_csv_path, index=False)

        fig = out_dir / "thread_scaling_vs_serial_baseline.png"
        plot_vs_serial_baseline(
            df=df,
            out_path=fig,
            serial_row=serial_row,
            hybrid_metric=METRIC_HYBRID,
            static_metric=METRIC_STATIC,
            serial_metric=METRIC_STATIC_SERIAL,
            title="Thread scaling vs 1-thread serial static BFS",
        )
    else:
        fig = None
        print("[warn] serial baseline missing; skip combined plot", file=sys.stderr)

    print(f"[done] CSV: {csv_path}")
    if combined_csv_path is not None:
        print(f"[done] CSV with speedup: {combined_csv_path}")
    if serial_csv_path is not None:
        print(f"[done] Serial CSV: {serial_csv_path}")
    if fig is not None:
        print(f"[done] Plot: {fig}")

    print("\n[multi-thread results]")
    show_cols = ["threads", METRIC_HYBRID, METRIC_STATIC]
    if "hybrid_speedup_vs_serial_static" in df.columns:
        show_cols += ["hybrid_speedup_vs_serial_static", "static_speedup_vs_serial_static"]
    print(df[show_cols])

    if serial_row is not None:
        print("\n[serial static bfs @ 1 thread]")
        print(pd.DataFrame([serial_row])[["threads", METRIC_STATIC_SERIAL]])


if __name__ == "__main__":
    main()



    #python3 test_thread_scaling.py \
#  --bin ./interval_graph_bfs \
#  --dataset_dir ../../dataset \
#  --dataset antarctica.iv.tsv \
##  --pred none \
 # --run_static_serial_once
 # */