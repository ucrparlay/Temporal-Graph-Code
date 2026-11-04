#!/usr/bin/env python3

import argparse
import random


def main():
    parser = argparse.ArgumentParser(
        description="Generate random vertex pairs for PC queries."
    )

    parser.add_argument("input")
    parser.add_argument("-n", type=int, default=100)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("-o", "--output", required=True)

    args = parser.parse_args()

    # Find maximum vertex ID
    max_vertex = -1

    with open(args.input, "r") as f:
        for line in f:
            if not line.strip() or line.startswith("#"):
                continue

            parts = line.split()
            u, v = int(parts[0]), int(parts[1])

            max_vertex = max(max_vertex, u, v)

    num_vertices = max_vertex + 1

    if num_vertices < 2:
        raise ValueError("Graph must contain at least two vertices.")

    rng = random.Random(args.seed)

    pairs = set()

    while len(pairs) < args.n:
        u = rng.randrange(num_vertices)
        v = rng.randrange(num_vertices)

        if u == v:
            continue

        pairs.add((u, v))

    with open(args.output, "w") as f:
        for u, v in sorted(pairs):
            f.write(f"{u} {v}\n")

    print(
        f"[Done] Generated {len(pairs)} PC pairs "
        f"from {num_vertices} vertices."
    )


if __name__ == "__main__":
    main()