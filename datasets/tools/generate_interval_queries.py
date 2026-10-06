import argparse
import random


def main():
    parser = argparse.ArgumentParser(
        description="Generate random point queries for an interval graph."
    )
    parser.add_argument(
        "input",
        help="Input interval TXT file: u v l r"
    )
    parser.add_argument(
        "-n",
        "--num-queries",
        type=int,
        default=20,
        help="Number of queries to generate (default: 20)"
    )
    parser.add_argument(
        "-o",
        "--output",
        required=True,
        help="Output query file"
    )
    parser.add_argument(
        "--seed",
        type=int,
        default=42,
        help="Random seed (default: 42)"
    )

    args = parser.parse_args()

    min_ts = None
    max_ts = None

    with open(args.input, "r") as f:
        for line in f:
            line = line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()

            if len(parts) < 4:
                continue

            try:
                l = int(parts[2])
                r = int(parts[3])
            except ValueError:
                continue

            if min_ts is None or l < min_ts:
                min_ts = l

            if max_ts is None or r > max_ts:
                max_ts = r

    if min_ts is None or max_ts is None:
        raise RuntimeError("No valid intervals found in input file.")

    if min_ts > max_ts:
        raise RuntimeError(
            f"Invalid timestamp range: [{min_ts}, {max_ts}]"
        )

    random.seed(args.seed)

    queries = [
        random.randint(min_ts, max_ts)
        for _ in range(args.num_queries)
    ]

    with open(args.output, "w") as f:
        for ts in queries:
            f.write(f"{ts}\n")

    print(
        f"Generated {args.num_queries} queries "
        f"from timestamp range [{min_ts}, {max_ts}]"
    )
    print(f"Output: {args.output}")


if __name__ == "__main__":
    main()