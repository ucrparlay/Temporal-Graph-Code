import argparse
from collections import defaultdict


def main():
    parser = argparse.ArgumentParser(
        description="Find highest-degree source vertices from a temporal graph."
    )
    parser.add_argument(
        "input",
        help="Input graph TXT file, e.g. u v timestamp"
    )
    parser.add_argument(
        "-n",
        "--num-sources",
        type=int,
        default=10,
        help="Number of source vertices to output (default: 10)"
    )
    parser.add_argument(
        "-o",
        "--output",
        required=True,
        help="Output sources file"
    )

    args = parser.parse_args()

    degree = defaultdict(int)

    with open(args.input, "r") as f:
        for line in f:
            line = line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()
            if len(parts) < 2:
                continue

            try:
                u = int(parts[0])
                v = int(parts[1])
            except ValueError:
                continue

            # Treat the graph as undirected.
            degree[u] += 1
            degree[v] += 1

    if not degree:
        raise RuntimeError("No valid edges found in input file.")

    sources = sorted(
        degree.items(),
        key=lambda x: (-x[1], x[0])
    )[:args.num_sources]

    with open(args.output, "w") as f:
        for vertex, _ in sources:
            f.write(f"{vertex}\n")

    print(f"Top {len(sources)} highest-degree vertices:")
    for vertex, deg in sources:
        print(f"  vertex={vertex}, degree={deg}")

    print(f"Output: {args.output}")


if __name__ == "__main__":
    main()