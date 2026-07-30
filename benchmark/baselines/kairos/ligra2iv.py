#!/usr/bin/env python3

import argparse
from array import array


def read_int_line(f) -> int:
    line = f.readline()
    if not line:
        raise EOFError("Unexpected end of file")
    return int(line)


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Convert WeightedTemporalAdjacencyGraph to 4-column iv.tsv"
    )
    parser.add_argument("input", help="Input .ligra file")
    parser.add_argument("output", help="Output .iv.tsv file")
    args = parser.parse_args()

    with open(args.input, "r", buffering=1024 * 1024) as fin:
        header = fin.readline().strip()
        if header != "WeightedTemporalAdjacencyGraph":
            raise ValueError(
                f"Unexpected header: {header!r}; "
                "expected 'WeightedTemporalAdjacencyGraph'"
            )

        n = read_int_line(fin)
        m = read_int_line(fin)

        print(f"Reading graph: n={n}, m={m}")

        offsets = array("Q")
        for _ in range(n):
            offsets.append(read_int_line(fin))
        offsets.append(m)

        dst = array("I")
        for _ in range(m):
            value = read_int_line(fin)
            if value > 0xFFFFFFFF:
                raise ValueError(f"Destination ID exceeds uint32: {value}")
            dst.append(value)

        for _ in range(m):
            read_int_line(fin)

        start = array("Q")
        for _ in range(m):
            start.append(read_int_line(fin))

        with open(args.output, "w", buffering=1024 * 1024) as fout:
            src = 0
            buffer = []
            buffer_limit = 100_000

            for edge_id in range(m):
                end_time = read_int_line(fin)

                while src + 1 < len(offsets) and edge_id >= offsets[src + 1]:
                    src += 1

                if src >= n:
                    raise ValueError(
                        f"Invalid offsets at edge position {edge_id}"
                    )

                buffer.append(
                    f"{src}\t{dst[edge_id]}\t"
                    f"{start[edge_id]}\t{end_time}\n"
                )

                if len(buffer) >= buffer_limit:
                    fout.writelines(buffer)
                    buffer.clear()

                if edge_id > 0 and edge_id % 10_000_000 == 0:
                    print(f"Processed {edge_id:,}/{m:,} edges")

            if buffer:
                fout.writelines(buffer)

    print(f"Wrote {m} edges to {args.output}")


if __name__ == "__main__":
    main()