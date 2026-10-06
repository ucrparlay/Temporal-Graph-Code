import argparse
import struct


UINT32 = 12
NONE = 0

INSERT = 0
DELETE = 1

HEADER_FORMAT = "<QQQBBBBB3x"
RECORD_FORMAT = "<IIIB"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input")
    parser.add_argument("output")
    args = parser.parse_args()

    num_vertices = 0
    num_intervals = 0
    unique_edges = set()

    with open(args.input, "r") as fin:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            cols = line.split()

            if len(cols) < 4:
                raise ValueError(f"Invalid interval line: {line}")

            u, v, st, ed = map(int, cols[:4])

            if st < 0 or ed < 0:
                raise ValueError(f"Negative timestamp: {line}")

            if st > ed:
                raise ValueError(f"Invalid interval: {line}")

            if u > 0xFFFFFFFF or v > 0xFFFFFFFF:
                raise ValueError(f"Vertex ID exceeds uint32: {line}")

            if st > 0xFFFFFFFF:
                raise ValueError(f"Start timestamp exceeds uint32: {line}")

            if ed >= 0xFFFFFFFF:
                raise ValueError(
                    f"Cannot encode DELETE at ed + 1: {line}"
                )

            num_vertices = max(num_vertices, u + 1, v + 1)
            unique_edges.add((u << 32) | v)
            num_intervals += 1

    num_unique_edges = len(unique_edges)
    total_updates = num_intervals * 2

    with open(args.output, "wb") as fout:
        fout.write(struct.pack(
            HEADER_FORMAT,
            num_vertices,
            num_unique_edges,
            total_updates,
            0,
            UINT32,
            UINT32,
            1,
            NONE,
        ))

        with open(args.input, "r") as fin:
            for line in fin:
                line = line.strip()

                if not line or line.startswith("#") or line.startswith("%"):
                    continue

                u, v, st, ed = map(int, line.split()[:4])

                fout.write(struct.pack(
                    RECORD_FORMAT,
                    u,
                    v,
                    st,
                    INSERT,
                ))

                fout.write(struct.pack(
                    RECORD_FORMAT,
                    u,
                    v,
                    ed + 1,
                    DELETE,
                ))

    print(f"Wrote:         {args.output}")
    print(f"Vertices:      {num_vertices}")
    print(f"Unique edges:  {num_unique_edges}")
    print(f"Intervals:     {num_intervals}")
    print(f"Total updates: {total_updates}")


if __name__ == "__main__":
    main()