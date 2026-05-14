#!/usr/bin/env python3
"""Pivot the long-form benchmark CSV into wide-form CSVs.

Input
-----
The CSV produced by run_benchmarks.sh / run_sequential.sh, with columns:
    graph,algorithm,mode,window_pct,ts_start,ts_end,avg_time_s,
    extract_s,load_s,read_raw_s,build_edges_s,build_csr_s,
    sort_s,convert_s,build_tree_s,filter_s,offsets_s,flatten_s,
    num_vertices,num_edges,window_edges,extra_info,
    unique_directed_edges,duplicate_edges

`mode` is "temporal" (online) or "static" (pre-extracted).
`window_pct` is e.g. "0-25pct" (range query, timestamp graph) or "10pct"
(single-point query, interval graph).
`window_edges` is the count of edges matching the time predicate;
`unique_directed_edges` is the number of distinct (u, v) directed pairs in
that window, and `duplicate_edges = window_edges - unique_directed_edges`.
All three are emitted by the static benchmarks (via EmitQueryInfo on the
extracted CSR) and reused for the matching temporal row in the pivot.

Outputs
-------
<input>_summary_timestamp.csv, <input>_summary_interval.csv:
    Two summary tables, split by graph type. Range-window rows (e.g. "0-25pct")
    go to the timestamp file; single-point rows (e.g. "10pct") to the interval
    file. Each file contains only the windows that occur in that family, so
    columns stay tight.
    Schema (per file):
        graph, num_edges,
        <w>_window_edges, <w>_window_unique_directed, <w>_window_duplicate
                                                  (one triple per window),
        <algo>_<w>_<mode>, <algo>_<w>_<mode>_reached
                                                  (per (algo, w, mode))
    Timing cells hold just <avg_time_s>; window_edges and the duplicate-
    edge counts have their own columns per window since they depend on
    (graph, window) only, not on algo/mode. The _reached column carries
    BFS visited-count (extra_info) — for non-BFS algorithms it is filled
    with "NA" since the metric doesn't apply.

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
    "unique_directed_edges", "duplicate_edges",
]


def label(window_pct: str) -> str:
    """'0-25pct' -> '0-25%', '10pct' -> '10%'."""
    if window_pct.endswith("pct"):
        return window_pct[:-3] + "%"
    return window_pct


def is_range_window(window_pct: str) -> bool:
    """Range windows ('0-25pct', ...) come from timestamp graphs; single-point
    windows ('10pct', ...) come from interval graphs."""
    return "-" in window_pct


def parse_float(s):
    if s is None or s == "" or s == "FAILED" or s == "N/A":
        return None
    try:
        return float(s)
    except ValueError:
        return None


def _write_summary(path, rows, index, algos):
    """Write one summary file from a subset of rows.

    `rows` is the long-form subset belonging to this graph family
    (timestamp or interval); `index` is the full lookup table; `algos`
    is the global algorithm order so columns are stable across files.
    """
    if not rows:
        return False

    windows = list(OrderedDict.fromkeys(r["window_pct"] for r in rows))
    graphs = list(OrderedDict.fromkeys(r["graph"] for r in rows))

    def graph_window_col(graph, w, col):
        # window_edges / unique_directed_edges / duplicate_edges depend on
        # (graph, w) only — same value across algo/mode. Static rows emit
        # them via EmitQueryInfo; temporal rows do not, so look at static
        # first and fall back to temporal if needed.
        for mode in ("static", "temporal"):
            for algo in algos:
                v = index.get((graph, algo, w, mode), {}).get(col, "")
                if v:
                    return v
        return ""

    header = ["graph", "num_edges"]
    for w in windows:
        wl = label(w)
        header += [f"{wl}_window_edges",
                   f"{wl}_window_unique_directed",
                   f"{wl}_window_duplicate"]
    for algo in algos:
        for w in windows:
            wl = label(w)
            for mode in ("temporal", "static"):
                header += [f"{algo}_{wl}_{mode}", f"{algo}_{wl}_{mode}_reached"]

    # Pull a per-graph value from any row that has it filled in.
    def graph_constant(graph, col):
        for algo in algos:
            for w in windows:
                for mode in ("temporal", "static"):
                    r = index.get((graph, algo, w, mode))
                    if r and r.get(col):
                        return r[col]
        return ""

    with open(path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(header)
        for graph in graphs:
            ne = graph_constant(graph, "num_edges")

            row = [graph, ne]
            for w in windows:
                row.append(graph_window_col(graph, w, "window_edges"))
                row.append(graph_window_col(graph, w, "unique_directed_edges"))
                row.append(graph_window_col(graph, w, "duplicate_edges"))
            for algo in algos:
                for w in windows:
                    for mode in ("temporal", "static"):
                        r = index.get((graph, algo, w, mode), {})
                        row.append(r.get("avg_time_s", ""))
                        if algo == "bfs":
                            row.append(r.get("extra_info", ""))
                        else:
                            row.append("NA")
            out.writerow(row)
    return True


def pivot(in_path: str, summary_ts_path: str, summary_iv_path: str,
          breakdown_path: str) -> None:
    with open(in_path, newline="") as f:
        rows = list(csv.DictReader(f))

    if not rows:
        sys.exit(f"error: input CSV is empty: {in_path}")

    algos = list(OrderedDict.fromkeys(r["algorithm"] for r in rows))

    index = {}
    for r in rows:
        k = (r["graph"], r["algorithm"], r["window_pct"], r["mode"])
        index[k] = r

    rows_ts = [r for r in rows if is_range_window(r["window_pct"])]
    rows_iv = [r for r in rows if not is_range_window(r["window_pct"])]

    wrote_ts = _write_summary(summary_ts_path, rows_ts, index, algos)
    wrote_iv = _write_summary(summary_iv_path, rows_iv, index, algos)
    if not (wrote_ts or wrote_iv):
        sys.exit(f"error: no summary rows produced from {in_path}")

    # ---- Breakdown: long-form, with window_edges filled in for temporal rows
    bh = ["graph", "algorithm", "mode", "window_pct"] + BREAKDOWN_COLS
    with open(breakdown_path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(bh)
        for r in rows:
            base = [r["graph"], r["algorithm"], r["mode"], r["window_pct"]]
            vals = []
            # window_edges / unique_directed_edges / duplicate_edges only
            # come from static rows; copy them to the matching temporal
            # row so per-row analysis is symmetric.
            per_window_cols = {"window_edges",
                               "unique_directed_edges",
                               "duplicate_edges"}
            for c in BREAKDOWN_COLS:
                v = r.get(c, "")
                if c in per_window_cols and not v and r["mode"] == "temporal":
                    v = index.get(
                        (r["graph"], r["algorithm"], r["window_pct"], "static"),
                        {},
                    ).get(c, "")
                vals.append(v)
            out.writerow(base + vals)

    return wrote_ts, wrote_iv


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input_csv", help="long-form benchmark CSV")
    ap.add_argument("--summary-timestamp",
                    help="output path for timestamp-graph summary "
                         "(default: <input>_summary_timestamp.csv)")
    ap.add_argument("--summary-interval",
                    help="output path for interval-graph summary "
                         "(default: <input>_summary_interval.csv)")
    ap.add_argument("--breakdown", help="output path for breakdown CSV "
                                          "(default: <input>_breakdown.csv)")
    args = ap.parse_args()

    base, _ = os.path.splitext(args.input_csv)
    summary_ts_path = args.summary_timestamp or f"{base}_summary_timestamp.csv"
    summary_iv_path = args.summary_interval or f"{base}_summary_interval.csv"
    breakdown_path = args.breakdown or f"{base}_breakdown.csv"

    wrote_ts, wrote_iv = pivot(args.input_csv, summary_ts_path,
                               summary_iv_path, breakdown_path)
    if wrote_ts:
        print(f"wrote {summary_ts_path}")
    else:
        print(f"(no timestamp rows; {summary_ts_path} not written)")
    if wrote_iv:
        print(f"wrote {summary_iv_path}")
    else:
        print(f"(no interval rows; {summary_iv_path} not written)")
    print(f"wrote {breakdown_path}")


if __name__ == "__main__":
    main()
