#!/usr/bin/env python3
"""Compute sequential / parallel speedup from long-form benchmark CSVs.

Inputs
------
  --sequential  Path to the long-form CSV from run_sequential.sh
                (single-thread baseline).
  --parallel    One or more paths to long-form CSVs from run_benchmarks.sh
                (multi-thread runs).  Multiple files are merged so you can
                feed timestamp + interval parallel runs at once.

Outputs
-------
<sequential>_speedup_summary.csv:
    graph, algorithm,
    <w>_temporal_speedup, <w>_static_speedup    (one pair per window w)
    speedup = sequential_avg / parallel_avg.

<sequential>_speedup_breakdown.csv:
    graph, algorithm, mode, window_pct,
    seq_<phase>, par_<phase>, speedup_<phase>   (for each phase column)
"""

import argparse
import csv
import os
import sys
from collections import OrderedDict


PHASE_COLS = [
    "avg_time_s",
    "load_s", "read_raw_s", "build_edges_s", "build_csr_s",
    "sort_s", "convert_s", "build_tree_s",
    "extract_s", "filter_s", "offsets_s", "flatten_s",
]


def label(window_pct: str) -> str:
    if window_pct.endswith("pct"):
        return window_pct[:-3] + "%"
    return window_pct


def parse_float(s):
    if s is None or s == "" or s == "FAILED" or s == "N/A":
        return None
    try:
        return float(s)
    except ValueError:
        return None


def speedup(seq, par) -> str:
    s = parse_float(seq)
    p = parse_float(par)
    if s is None or p is None or p <= 0:
        return ""
    return f"{s / p:.4f}"


def load_csv(path: str):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def index_by_key(rows):
    idx = {}
    for r in rows:
        k = (r["graph"], r["algorithm"], r["mode"], r["window_pct"])
        idx[k] = r
    return idx


def main() -> None:
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("--sequential", required=True,
                    help="long-form CSV from run_sequential.sh")
    ap.add_argument("--parallel", required=True, nargs="+",
                    help="one or more long-form CSVs from run_benchmarks.sh")
    ap.add_argument("--summary", help="output path for speedup summary CSV "
                                       "(default: <seq>_speedup_summary.csv)")
    ap.add_argument("--breakdown", help="output path for speedup breakdown CSV "
                                          "(default: <seq>_speedup_breakdown.csv)")
    args = ap.parse_args()

    seq_rows = load_csv(args.sequential)
    par_rows = []
    for p in args.parallel:
        par_rows.extend(load_csv(p))

    if not seq_rows:
        sys.exit(f"error: sequential CSV is empty: {args.sequential}")

    seq_idx = index_by_key(seq_rows)
    par_idx = index_by_key(par_rows)

    # Iteration order: walk the sequential CSV (it is the baseline). Rows that
    # are present in parallel but not in sequential are ignored — speedup is
    # undefined without a sequential reference.
    keys = list(OrderedDict.fromkeys(
        (r["graph"], r["algorithm"], r["mode"], r["window_pct"]) for r in seq_rows))
    ga_pairs = list(OrderedDict.fromkeys((k[0], k[1]) for k in keys))
    windows = list(OrderedDict.fromkeys(k[3] for k in keys))

    base, _ = os.path.splitext(args.sequential)
    summary_path = args.summary or f"{base}_speedup_summary.csv"
    breakdown_path = args.breakdown or f"{base}_speedup_breakdown.csv"

    # ---- Speedup summary (wide form) ----
    header = ["graph", "algorithm"]
    for w in windows:
        wl = label(w)
        header += [f"{wl}_temporal_speedup", f"{wl}_static_speedup"]

    with open(summary_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(header)
        for graph, algo in ga_pairs:
            row = [graph, algo]
            for w in windows:
                t_seq = seq_idx.get((graph, algo, "temporal", w), {}).get("avg_time_s", "")
                t_par = par_idx.get((graph, algo, "temporal", w), {}).get("avg_time_s", "")
                s_seq = seq_idx.get((graph, algo, "static", w), {}).get("avg_time_s", "")
                s_par = par_idx.get((graph, algo, "static", w), {}).get("avg_time_s", "")
                row += [speedup(t_seq, t_par), speedup(s_seq, s_par)]
            out.writerow(row)
    print(f"wrote {summary_path}")

    # ---- Speedup breakdown (long form, per phase) ----
    bh = ["graph", "algorithm", "mode", "window_pct"]
    for c in PHASE_COLS:
        bh += [f"seq_{c}", f"par_{c}", f"speedup_{c}"]

    with open(breakdown_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(bh)
        for k in keys:
            graph, algo, mode, w = k
            seq = seq_idx.get(k, {})
            par = par_idx.get(k, {})
            row = [graph, algo, mode, w]
            for c in PHASE_COLS:
                sv = seq.get(c, "")
                pv = par.get(c, "")
                row += [sv, pv, speedup(sv, pv)]
            out.writerow(row)
    print(f"wrote {breakdown_path}")


if __name__ == "__main__":
    main()
