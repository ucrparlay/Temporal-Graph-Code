#!/usr/bin/env python3
"""Convert old-style summary CSVs into the new split layout.

Old cell format: '<avg_time_s> (<window_edges>/<num_edges>)'.
New layout:      bare '<avg_time_s>' cells, plus a '<w>_window_edges' column
                 per window inserted right after 'num_edges'.

Used to retrofit summary_timestamp.csv / summary_interval.csv files that were
written before csv_pivot.py was updated. Newer runs already emit the new
layout directly.

Each input is rewritten in place; the original is kept as <input>.bak.
"""

import argparse
import csv
import re
import shutil
import sys


CELL_RE = re.compile(r"^(.*?)\s*\((\d+)/\d+\)$")
# Data columns are '<algo>_<window>_<mode>' with mode in {temporal, static}.
# Windows like '10%' or '0-25%' don't contain underscores, so anchoring on
# '_(temporal|static)$' and splitting the rest on the last '_' is safe.
HEADER_RE = re.compile(r"^(?P<algo>.+)_(?P<window>[^_]+)_(?P<mode>temporal|static)$")


def parse_cell(s):
    """Return (time_str, window_edges_or_None). FAILED/empty pass through."""
    if s in ("", "FAILED", "N/A"):
        return s, None
    m = CELL_RE.match(s)
    if not m:
        return s, None
    return m.group(1), m.group(2)


def convert(path):
    with open(path, newline="") as f:
        reader = csv.reader(f)
        header = next(reader)
        rows = list(reader)

    if header[:2] != ["graph", "num_edges"]:
        sys.exit(f"{path}: unexpected header start {header[:2]!r}")

    data_cols = header[2:]
    parsed_cols = []
    windows = []
    seen = set()
    for c in data_cols:
        m = HEADER_RE.match(c)
        if not m:
            sys.exit(f"{path}: can't parse data column {c!r}")
        w = m.group("window")
        if w not in seen:
            seen.add(w)
            windows.append(w)
        parsed_cols.append((m.group("algo"), w, m.group("mode")))

    new_header = (
        ["graph", "num_edges"]
        + [f"{w}_window_edges" for w in windows]
        + data_cols
    )

    new_rows = []
    for row in rows:
        graph, ne = row[0], row[1]
        body = row[2:]

        we_by_window = {}
        new_body = []
        for (_algo, w, _mode), cell in zip(parsed_cols, body):
            time_str, we = parse_cell(cell)
            new_body.append(time_str)
            if we is not None and w not in we_by_window:
                we_by_window[w] = we

        we_block = [we_by_window.get(w, "") for w in windows]
        new_rows.append([graph, ne] + we_block + new_body)

    shutil.copyfile(path, path + ".bak")
    with open(path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(new_header)
        out.writerows(new_rows)


def main():
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("inputs", nargs="+", help="summary CSVs to convert in place")
    args = ap.parse_args()
    for p in args.inputs:
        convert(p)
        print(f"converted {p} (backup: {p}.bak)")


if __name__ == "__main__":
    main()
