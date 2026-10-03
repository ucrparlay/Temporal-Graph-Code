import argparse


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input")
    parser.add_argument("output")
    args = parser.parse_args()

    edges = []
    timestamps = set()

    with open(args.input, "r") as fin:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            u, v, l, r = map(int, line.split()[:4])

            edges.append((u, v, l, r))
            timestamps.add(l)
            timestamps.add(r)

    timestamp_map = {
        t: i for i, t in enumerate(sorted(timestamps))
    }

    with open(args.output, "w") as fout:
        for u, v, l, r in edges:
            fout.write(
                f"{u} {v} {timestamp_map[l]} {timestamp_map[r]}\n"
            )

    print(f"Edges: {len(edges)}")
    print(f"Discrete timestamps: {len(timestamp_map)}")
    print(f"Wrote: {args.output}")


if __name__ == "__main__":
    main()