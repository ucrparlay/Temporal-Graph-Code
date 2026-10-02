import argparse
import random


def get_tmax(filename):
    tmax = None

    with open(filename, "r") as f:
        for line in f:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            cols = line.split()
            if len(cols) < 3:
                continue

            t = int(cols[2])

            if tmax is None or t > tmax:
                tmax = t

    if tmax is None:
        raise ValueError("No valid timestamp found in input graph.")

    return tmax


def main():
    parser = argparse.ArgumentParser(
        description="Generate random timestamp-window queries."
    )

    parser.add_argument(
        "graph",
        help="Input timestamp graph: src dst timestamp"
    )

    parser.add_argument(
        "-r", "--ratio",
        type=float,
        required=True,
        help="Window length ratio, 0 < ratio < 1"
    )

    parser.add_argument(
        "-n", "--num",
        type=int,
        required=True,
        help="Number of queries"
    )

    parser.add_argument(
        "-o", "--output",
        default="timestamp_query.txt",
        help="Output query file"
    )

    parser.add_argument(
        "--seed",
        type=int,
        default=1,
        help="Random seed (default: 1)"
    )

    args = parser.parse_args()

    if not 0 < args.ratio < 1:
        raise ValueError("ratio must satisfy 0 < ratio < 1")

    if args.num <= 0:
        raise ValueError("num must be positive")

    tmax = get_tmax(args.graph)

    window_len = int(tmax * args.ratio)

    random.seed(args.seed)

    with open(args.output, "w") as fout:
        for _ in range(args.num):
            ts = random.randint(0, tmax - window_len)
            te = ts + window_len
            fout.write(f"{ts} {te}\n")

    print(f"Graph:         {args.graph}")
    print(f"tmax:          {tmax}")
    print(f"Window ratio:  {args.ratio}")
    print(f"Window length: {window_len}")
    print(f"Queries:       {args.num}")
    print(f"Output:        {args.output}")


if __name__ == "__main__":
    main()