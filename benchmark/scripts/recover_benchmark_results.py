#!/usr/bin/env python3
import csv
import sys
import re
from pathlib import Path


RESULTS_DIR = Path("/home/yliu908/Dev/Temporal-Graph-Code/benchmark/results")
DEFAULT_OUT_CSV = Path("/tmp/benchmark_results_recovered.csv")

HEADER = [
    "graph",
    "algorithm",
    "mode",
    "window_pct",
    "ts_start",
    "ts_end",
    "avg_time_s",
    "extract_s",
    "load_s",
    "num_vertices",
    "num_edges",
    "extra_info",
]

ALGOS = ("bfs", "pagerank", "sssp", "cc", "kcore")
MODES = ("temporal", "static", "baseline")


def parse_name(path: Path):
    stem = path.stem
    for algo in ALGOS:
        algo_token = f"_{algo}_"
        pos = stem.rfind(algo_token)
        if pos == -1:
            continue
        left = stem[:pos]
        window = stem[pos + len(algo_token):]
        for mode in MODES:
            mode_token = f"_{mode}"
            if left.endswith(mode_token):
                graph = left[: -len(mode_token)]
                if graph:
                    return graph, algo, mode, window
    return None


def first_match(pattern: str, text: str):
    m = re.search(pattern, text, re.MULTILINE)
    return m.group(1) if m else ""


def last_match(pattern: str, text: str):
    matches = re.findall(pattern, text, re.MULTILINE)
    return matches[-1] if matches else ""


def parse_log(path: Path):
    parsed = parse_name(path)
    if parsed is None:
        return None
    graph, algo, mode, window = parsed

    text = path.read_text(errors="replace")
    ts_window = first_match(r"ts_window=\[(\d+,\d+)\]", text)
    ts_start, ts_end = ("", "")
    if ts_window:
        ts_start, ts_end = ts_window.split(",", 1)

    n = first_match(r"\bn=(\d+)\b", text)
    m = first_match(r"\bm=(\d+)\b", text)
    load_s = first_match(r"\bload_s=([0-9.e+-]+)\b", text)
    extract_s = last_match(r"\bextract_s=([0-9.e+-]+)\b", text)
    avg_time_s = last_match(r"\bavg_time_s=([0-9.e+-]+)\b", text)

    extra_patterns = {
        "bfs": r"\breached=(\d+)\b",
        "pagerank": r"\bconverged_iters=(\d+)\b",
        "sssp": r"\breachable=(\d+)\b",
        "cc": r"\bcomponents=(\d+)\b",
        "kcore": r"\blargest_core=(\d+)\b",
    }
    extra = last_match(extra_patterns[algo], text)

    if not avg_time_s:
        avg_time_s = "FAILED"

    return [
        graph,
        algo,
        mode,
        window,
        ts_start,
        ts_end,
        avg_time_s,
        extract_s,
        load_s,
        n,
        m,
        extra,
    ]


def main():
    out_csv = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_OUT_CSV
    rows = []
    for path in sorted(RESULTS_DIR.glob("*.log")):
        row = parse_log(path)
        if row is not None:
            rows.append(row)

    with out_csv.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(HEADER)
        writer.writerows(rows)

    print(f"wrote {len(rows)} rows to {out_csv}")


if __name__ == "__main__":
    main()
