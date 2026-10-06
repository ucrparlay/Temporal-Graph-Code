import argparse
import random


def get_time_range(filename):
    tmin = None
    tmax = None

    with open(filename, "r") as fin:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            cols = line.split()
            if len(cols) < 3:
                continue

            t = int(cols[2])

            if tmin is None or t < tmin:
                tmin = t

            if tmax is None or t > tmax:
                tmax = t

    if tmin is None:
        raise ValueError("No valid timestamp found in input graph.")

    return tmin, tmax


def main():
    parser = argparse.ArgumentParser(
        description="Convert timestamp TXT to interval TXT."
    )

    parser.add_argument(
        "input",
        help="Input timestamp graph: src dst timestamp"
    )

    parser.add_argument(
        "output",
        help="Output interval graph: src dst start end"
    )

    parser.add_argument(
        "-a", "--alpha",
        type=float,
        default=1.0,
        help="Maximum interval-length ratio (default: 1.0)"
    )

    parser.add_argument(
        "--seed",
        type=int,
        default=1,
        help="Random seed (default: 1)"
    )

    args = parser.parse_args()

    if args.alpha < 0:
        raise ValueError("alpha must be non-negative")

    tmin, tmax = get_time_range(args.input)

    max_length = int((tmax - tmin) * args.alpha)

    rng = random.Random(args.seed)

    num_edges = 0

    with open(args.input, "r") as fin, open(args.output, "w") as fout:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            cols = line.split()
            if len(cols) < 3:
                continue

            u = cols[0]
            v = cols[1]
            t = int(cols[2])

            upper = min(tmax, t + max_length)
            r = rng.randint(t, upper)

            fout.write(f"{u} {v} {t} {r}\n")
            num_edges += 1

    print(f"Input:   {args.input}")
    print(f"Output:  {args.output}")
    print(f"Edges:   {num_edges}")
    print(f"tmin:    {tmin}")
    print(f"tmax:    {tmax}")
    print(f"alpha:   {args.alpha}")


if __name__ == "__main__":
    main()