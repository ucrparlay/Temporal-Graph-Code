import argparse


def main():
    parser = argparse.ArgumentParser(
        description="Discretize temporal edge timestamps to consecutive integers."
    )
    parser.add_argument("input", help="Input edge list: src dst timestamp")
    parser.add_argument("output", help="Output edge list with discretized timestamps")
    args = parser.parse_args()

    edges = []

    with open(args.input, "r") as fin:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            cols = line.split()
            if len(cols) < 3:
                continue

            u = cols[0]
            v = cols[1]
            t = int(cols[-1])

            edges.append((t, u, v))

    edges.sort(key=lambda x: (x[0], int(x[1]), int(x[2])))

    last_t = None
    discrete_t = -1

    with open(args.output, "w") as fout:
        for t, u, v in edges:
            if t != last_t:
                discrete_t += 1
                last_t = t

            fout.write(f"{u} {v} {discrete_t}\n")

    print(f"Input edges: {len(edges)}")
    print(f"Discrete timestamps: {discrete_t + 1}")
    print(f"Wrote: {args.output}")


if __name__ == "__main__":
    main()