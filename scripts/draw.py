#!/usr/bin/env python3
# -*- coding: utf-8 -*-

import argparse
import os
import numpy as np
import matplotlib.pyplot as plt


def read_coverage_csv(path):
    """
    Robust CSV reader:
    accepts:
      - with header: t,coverage  or time,coverage
      - without header: two columns
    returns: t (int64), cov (float64)
    """
    # Try load with numpy; handle header automatically.
    try:
        data = np.genfromtxt(path, delimiter=",", names=True, dtype=None, encoding=None)
        # names=True => structured array if header exists
        if hasattr(data, "dtype") and data.dtype.names is not None:
            names = [n.lower() for n in data.dtype.names]
            # find time column
            tcol = None
            for cand in ["t", "time", "ts", "timestamp"]:
                if cand in names:
                    tcol = data.dtype.names[names.index(cand)]
                    break
            if tcol is None:
                tcol = data.dtype.names[0]
            # find coverage column
            ccol = None
            for cand in ["coverage", "cov", "ratio", "fraction", "pct"]:
                if cand in names:
                    ccol = data.dtype.names[names.index(cand)]
                    break
            if ccol is None:
                ccol = data.dtype.names[1] if len(data.dtype.names) > 1 else data.dtype.names[0]
            t = np.asarray(data[tcol], dtype=np.int64)
            cov = np.asarray(data[ccol], dtype=np.float64)
            return t, cov
    except Exception:
        pass

    # Fallback: no header
    raw = np.genfromtxt(path, delimiter=",", dtype=np.float64)
    if raw.ndim == 1 and raw.size == 0:
        raise RuntimeError(f"Empty coverage csv: {path}")
    if raw.ndim == 1:
        raise RuntimeError(f"Coverage csv must have 2 columns: {path}")
    t = raw[:, 0].astype(np.int64)
    cov = raw[:, 1].astype(np.float64)
    return t, cov


def plot_coverage(t, cov, out_path, normalize_time=False):
    # sort by t just in case
    idx = np.argsort(t)
    t = t[idx]
    cov = cov[idx]

    x = t.astype(np.float64)
    xlabel = "time"
    if normalize_time:
        tmin = float(t[0])
        tmax = float(t[-1])
        denom = (tmax - tmin) if (tmax > tmin) else 1.0
        x = (x - tmin) / denom
        xlabel = "normalized time in [0,1]"

    plt.figure()
    plt.plot(x, cov)
    plt.xlabel(xlabel)
    plt.ylabel("fraction of intervals covering t")
    plt.title("Interval coverage over time")
    plt.grid(True, which="both", linestyle="--", linewidth=0.5, alpha=0.6)
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)
    plt.close()


def plot_degree_hist(deg, out_path, max_k=None, logx=False):
    deg = np.asarray(deg, dtype=np.int64)
    deg = deg[deg >= 0]
    if deg.size == 0:
        raise RuntimeError("Empty degree array")

    if max_k is not None:
        cap = int(max_k)
        deg_plot = np.minimum(deg, cap)
        title_suffix = f" (degrees capped at {cap})"
    else:
        deg_plot = deg
        title_suffix = ""

    plt.figure()
    plt.hist(deg_plot, bins=200)
    plt.xlabel("degree" + (" (capped)" if max_k is not None else ""))
    plt.ylabel("count of vertices")
    plt.title("Degree histogram" + title_suffix)
    if logx:
        plt.xscale("log")
    plt.yscale("log")  # usually helps; remove if you dislike
    plt.grid(True, which="both", linestyle="--", linewidth=0.5, alpha=0.6)
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)
    plt.close()


def plot_degree_ccdf(deg, out_path, max_k=None):
    """
    CCDF: P(D >= k)
    Best shown in log-log for heavy tails.
    """
    deg = np.asarray(deg, dtype=np.int64)
    deg = deg[deg >= 0]
    if deg.size == 0:
        raise RuntimeError("Empty degree array")

    if max_k is None:
        max_k = int(deg.max())
    else:
        max_k = int(max_k)

    # histogram counts for degrees 0..max_k (cap bigger degrees into max_k)
    dcap = np.minimum(deg, max_k)
    counts = np.bincount(dcap, minlength=max_k + 1).astype(np.int64)

    # CCDF: from high to low
    suffix = np.cumsum(counts[::-1])[::-1]
    ccdf = suffix / float(deg.size)

    k = np.arange(max_k + 1, dtype=np.int64)
    # avoid k=0 on log axis; start from 1
    k2 = k[1:]
    ccdf2 = ccdf[1:]

    plt.figure()
    plt.plot(k2, ccdf2)
    plt.xscale("log")
    plt.yscale("log")
    plt.xlabel("degree k (log)")
    plt.ylabel("P(D >= k) (log)")
    plt.title("Degree CCDF (log-log)")
    plt.grid(True, which="both", linestyle="--", linewidth=0.5, alpha=0.6)
    plt.tight_layout()
    plt.savefig(out_path, dpi=200)
    plt.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("coverage_csv", help="stackoverflow_iv_coverage.csv")
    ap.add_argument("degrees_npy", help="stackoverflow_iv_degrees.npy")
    ap.add_argument("--out_dir", default=".", help="output directory for figures")
    ap.add_argument("--cap_degree", type=int, default=None,
                    help="cap degrees at this value for hist/ccdf stability")
    ap.add_argument("--no_norm_time", action="store_true",
                    help="do not output normalized-time coverage plot")
    ap.add_argument("--hist_logx", action="store_true",
                    help="use log-x for degree histogram")
    args = ap.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)

    # coverage
    t, cov = read_coverage_csv(args.coverage_csv)
    plot_coverage(t, cov, os.path.join(args.out_dir, "coverage.png"), normalize_time=False)
    if not args.no_norm_time:
        plot_coverage(t, cov, os.path.join(args.out_dir, "coverage_norm_time.png"), normalize_time=True)

    # degrees
    deg = np.load(args.degrees_npy, mmap_mode="r")  # mmap to stay light
    plot_degree_hist(deg, os.path.join(args.out_dir, "degree_hist.png"),
                     max_k=args.cap_degree, logx=args.hist_logx)
    plot_degree_ccdf(deg, os.path.join(args.out_dir, "degree_ccdf.png"),
                     max_k=args.cap_degree)

    # quick text summary
    d = np.asarray(deg, dtype=np.int64)
    d = d[d >= 0]
    print("[summary] n =", d.size)
    print("[summary] degree min/mean/median/max =",
          int(d.min()), float(d.mean()), float(np.median(d)), int(d.max()))
    for p in [90, 95, 99, 99.9]:
        print(f"[summary] degree p{p} =", float(np.percentile(d, p)))


if __name__ == "__main__":
    main()

#python draw.py stackoverflow_iv_coverage.csv stackoverflow_iv_degrees.npy