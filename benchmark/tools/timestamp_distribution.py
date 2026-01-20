#!/usr/bin/env python3
import argparse
import sys


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Compute timestamp distribution for temporal graph files (u v t)."
    )
    parser.add_argument("graph", help="Path to temporal graph file (space-separated u v t).")
    parser.add_argument(
        "--bin",
        type=int,
        default=1,
        help="Bucket size for timestamps (default: 1, i.e., exact timestamps).",
    )
    parser.add_argument(
        "--out",
        default="",
        help="Optional output file path. Defaults to stdout.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.bin <= 0:
        print("error: --bin must be positive", file=sys.stderr)
        return 2

    counts = {}
    min_ts = None
    max_ts = None
    total_edges = 0

    try:
        with open(args.graph, "r", encoding="utf-8") as f:
            for line_no, line in enumerate(f, 1):
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                parts = line.split()
                if len(parts) < 3:
                    print(
                        f"warning: skipping line {line_no} (expected 3 columns)",
                        file=sys.stderr,
                    )
                    continue
                try:
                    ts = int(parts[2])
                except ValueError:
                    print(
                        f"warning: skipping line {line_no} (invalid timestamp)",
                        file=sys.stderr,
                    )
                    continue

                bucket = (ts // args.bin) * args.bin
                counts[bucket] = counts.get(bucket, 0) + 1
                total_edges += 1
                if min_ts is None or ts < min_ts:
                    min_ts = ts
                if max_ts is None or ts > max_ts:
                    max_ts = ts
    except OSError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    out = open(args.out, "w", encoding="utf-8") if args.out else sys.stdout
    try:
        if min_ts is not None:
            out.write(f"# edges: {total_edges}\n")
            out.write(f"# min_ts: {min_ts}\n")
            out.write(f"# max_ts: {max_ts}\n")
            out.write(f"# bin_size: {args.bin}\n")
        for bucket in sorted(counts):
            out.write(f"{bucket} {counts[bucket]}\n")
    finally:
        if out is not sys.stdout:
            out.close()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
