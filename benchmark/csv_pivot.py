#!/usr/bin/env python3
"""Pivot the long-form benchmark CSV into two wide-form CSVs.

Input
-----
The CSV produced by run_benchmarks.sh / run_sequential.sh, with columns:
    graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,
    extract_s,load_s,read_raw_s,build_edges_s,build_csr_s,
    sort_s,convert_s,build_tree_s,filter_s,offsets_s,flatten_s,
    num_vertices,num_edges,window_edges,extra_info

`mode` is "temporal" (online) or "static" (pre-extracted).
`window_pct` is e.g. "0-25pct" (range query) or "10pct" (single-point query).
`window_edges` is the count of edges matching the time predicate; emitted by
the static benchmarks and reused for the matching temporal row in the pivot.

Outputs
-------
<input>_summary.csv:
    One row per graph. Columns are grouped algorithm -> window -> mode:
        graph, num_edges,
        <algo>_<w>_temporal, <algo>_<w>_static    (one pair per (algo, w))
    Cell value: "<avg_time_s> (<window_edges>/<num_edges>)".
    A trailing num_edges column lets the reader recover the denominator.

<input>_breakdown.csv:
    Long-form, one row per (graph, algorithm, mode, window_pct), with all
    timing phases plus window_edges / num_edges. Useful for spreadsheets.
"""

import argparse
import csv
import os
import sys
from collections import OrderedDict


BREAKDOWN_COLS = [
    "avg_time_s",
    "load_s", "read_raw_s", "build_edges_s", "build_csr_s",
    "sort_s", "convert_s", "build_tree_s",
    "extract_s", "filter_s", "offsets_s", "flatten_s",
    "num_vertices", "num_edges", "window_edges", "extra_info",
]


def label(window_pct: str) -> str:
    """'0-25pct' -> '0-25%', '10pct' -> '10%'."""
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


def format_cell(avg_time: str, window_edges: str, num_edges: str) -> str:
    """Render a summary cell as '<time> (<window_edges>/<total>)'."""
    if avg_time in ("", "FAILED", "N/A"):
        return avg_time or ""
    we = window_edges if window_edges not in (None, "") else "?"
    ne = num_edges if num_edges not in (None, "") else "?"
    return f"{avg_time} ({we}/{ne})"


def pivot(in_path: str, summary_path: str, breakdown_path: str) -> None:
    with open(in_path, newline="") as f:
        rows = list(csv.DictReader(f))

    if not rows:
        sys.exit(f"error: input CSV is empty: {in_path}")

    # First-seen order for stable column layout.
    algos = list(OrderedDict.fromkeys(r["algorithm"] for r in rows))
    windows = list(OrderedDict.fromkeys(r["window_pct"] for r in rows))
    graphs = list(OrderedDict.fromkeys(r["graph"] for r in rows))

    # Index: (graph, algorithm, window_pct, mode) -> row.
    index = {}
    for r in rows:
        k = (r["graph"], r["algorithm"], r["window_pct"], r["mode"])
        index[k] = r

    # window_edges is a property of (graph, algo, window) and is only emitted
    # by static; let temporal cells borrow it from the static row.
    def cell_window_edges(graph, algo, w, mode):
        cur = index.get((graph, algo, w, mode), {}).get("window_edges", "")
        if cur:
            return cur
        if mode == "temporal":
            return index.get((graph, algo, w, "static"), {}).get("window_edges", "")
        return ""

    # ---- Summary: row = graph, columns grouped algorithm -> window -> mode ----
    header = ["graph", "num_edges"]
    for algo in algos:
        for w in windows:
            wl = label(w)
            header += [f"{algo}_{wl}_temporal", f"{algo}_{wl}_static"]

    with open(summary_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(header)
        for graph in graphs:
            # num_edges is constant for a given graph; pull it from any row.
            ne = ""
            for algo in algos:
                for w in windows:
                    for mode in ("temporal", "static"):
                        r = index.get((graph, algo, w, mode))
                        if r and r.get("num_edges"):
                            ne = r["num_edges"]
                            break
                    if ne:
                        break
                if ne:
                    break

            row = [graph, ne]
            for algo in algos:
                for w in windows:
                    for mode in ("temporal", "static"):
                        r = index.get((graph, algo, w, mode), {})
                        avg = r.get("avg_time_s", "")
                        we = cell_window_edges(graph, algo, w, mode)
                        row.append(format_cell(avg, we, ne))
            out.writerow(row)

    # ---- Breakdown: long-form, with window_edges filled in for temporal rows
    bh = ["graph", "algorithm", "mode", "window_pct"] + BREAKDOWN_COLS
    with open(breakdown_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(bh)
        for r in rows:
            base = [r["graph"], r["algorithm"], r["mode"], r["window_pct"]]
            vals = []
            for c in BREAKDOWN_COLS:
                v = r.get(c, "")
                if c == "window_edges" and not v and r["mode"] == "temporal":
                    v = index.get(
                        (r["graph"], r["algorithm"], r["window_pct"], "static"),
                        {},
                    ).get("window_edges", "")
                vals.append(v)
            out.writerow(base + vals)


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
