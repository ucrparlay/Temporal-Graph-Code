#!/usr/bin/env python3
"""Pivot the long-form benchmark CSV into two wide-form CSVs.

Input
-----
The CSV produced by run_benchmarks.sh / run_sequential.sh, with columns:
    graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,
    extract_s,load_s,read_raw_s,build_edges_s,build_csr_s,
    sort_s,convert_s,build_tree_s,filter_s,offsets_s,flatten_s,
    num_vertices,num_edges,extra_info

`mode` is "temporal" (online) or "static" (pre-extracted).
`window_pct` is e.g. "0-25pct" (range query) or "10pct" (single-point query).

Outputs
-------
<input>_summary.csv:
    graph, algorithm,
    <w>_temporal, <w>_static, <w>_slowdown   (one triplet per window w)
    where slowdown = temporal_avg / static_avg.

<input>_breakdown.csv:
    graph, algorithm, mode, window_pct,
    avg_time_s, load_s, read_raw_s, build_edges_s, build_csr_s,
    sort_s, convert_s, build_tree_s,
    extract_s, filter_s, offsets_s, flatten_s,
    num_vertices, num_edges, extra_info

Window order in the summary preserves first-seen order in the input CSV.
"""

import argparse
import csv
import os
import sys
from collections import OrderedDict, defaultdict


BREAKDOWN_COLS = [
    "avg_time_s",
    "load_s", "read_raw_s", "build_edges_s", "build_csr_s",
    "sort_s", "convert_s", "build_tree_s",
    "extract_s", "filter_s", "offsets_s", "flatten_s",
    "num_vertices", "num_edges", "extra_info",
]


def label(window_pct: str) -> str:
    """'0-25pct' -> '0-25%', '10pct' -> '10%'."""
    if window_pct.endswith("pct"):
        return window_pct[:-3] + "%"
    return window_pct


def parse_float(s: str):
    if s is None or s == "" or s == "FAILED" or s == "N/A":
        return None
    try:
        return float(s)
    except ValueError:
        return None


def slowdown(temporal: str, static: str) -> str:
    t = parse_float(temporal)
    s = parse_float(static)
    if t is None or s is None or s <= 0:
        return ""
    return f"{t / s:.4f}"


def pivot(in_path: str, summary_path: str, breakdown_path: str) -> None:
    with open(in_path, newline="") as f:
        rows = list(csv.DictReader(f))

    if not rows:
        sys.exit(f"error: input CSV is empty: {in_path}")

    # Preserve first-seen order for windows and (graph, algorithm) keys.
    windows = list(OrderedDict.fromkeys(r["window_pct"] for r in rows))
    keys = list(OrderedDict.fromkeys((r["graph"], r["algorithm"]) for r in rows))

    # Index: (graph, algorithm, window_pct, mode) -> row.
    index = {}
    for r in rows:
        k = (r["graph"], r["algorithm"], r["window_pct"], r["mode"])
        index[k] = r

    # ---- Summary ----
    header = ["graph", "algorithm"]
    for w in windows:
        wl = label(w)
        header += [f"{wl}_temporal", f"{wl}_static", f"{wl}_slowdown"]

    with open(summary_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(header)
        for graph, algo in keys:
            row = [graph, algo]
            for w in windows:
                t = index.get((graph, algo, w, "temporal"), {}).get("avg_time_s", "")
                s = index.get((graph, algo, w, "static"), {}).get("avg_time_s", "")
                row += [t, s, slowdown(t, s)]
            out.writerow(row)

    # ---- Breakdown ----
    bh = ["graph", "algorithm", "mode", "window_pct"] + BREAKDOWN_COLS
    with open(breakdown_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(bh)
        for r in rows:
            base = [r["graph"], r["algorithm"], r["mode"], r["window_pct"]]
            out.writerow(base + [r.get(c, "") for c in BREAKDOWN_COLS])


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input_csv", help="long-form benchmark CSV")
    ap.add_argument("--summary", help="output path for summary CSV "
                                       "(default: <input>_summary.csv)")
    ap.add_argument("--breakdown", help="output path for breakdown CSV "
                                          "(default: <input>_breakdown.csv)")
    args = ap.parse_args()

    base, _ = os.path.splitext(args.input_csv)
    summary_path = args.summary or f"{base}_summary.csv"
    breakdown_path = args.breakdown or f"{base}_breakdown.csv"

    pivot(args.input_csv, summary_path, breakdown_path)
    print(f"wrote {summary_path}")
    print(f"wrote {breakdown_path}")


if __name__ == "__main__":
    main()
