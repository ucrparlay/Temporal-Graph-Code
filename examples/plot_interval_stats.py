#!/usr/bin/env python3
import argparse
import csv
from pathlib import Path

import matplotlib.pyplot as plt


def main() -> None:
    parser = argparse.ArgumentParser(description="Plot interval_stats CSV.")
    parser.add_argument("csv_path", help="Path to interval_stats CSV")
    parser.add_argument("--out", default="interval_stats.png",
                        help="Output image path (png)")
    args = parser.parse_args()

    csv_path = Path(args.csv_path)
    if not csv_path.exists():
        raise SystemExit(f"CSV not found: {csv_path}")

    bins = []
    starts = []
    ends = []
    counts = []
    with csv_path.open(newline="") as f:
        reader = csv.DictReader(f)
        for row in reader:
            bins.append(int(row["bin"]))
            starts.append(int(row["start"]))
            ends.append(int(row["end"]))
            counts.append(int(row["count"]))

    centers = [(s + e) / 2 for s, e in zip(starts, ends)]
    widths = [e - s + 1 for s, e in zip(starts, ends)]

    plt.figure(figsize=(10, 4))
    plt.bar(centers, counts, width=widths, align="center", edgecolor="black")
    plt.xlabel("Time")
    plt.ylabel("Edge count")
    plt.title("Edges per time interval")
    plt.tight_layout()
    plt.savefig(args.out, dpi=200)
    print(f"Wrote {args.out}")


if __name__ == "__main__":
    main()
