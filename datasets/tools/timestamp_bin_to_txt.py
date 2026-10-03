import argparse
import struct


def main():
    parser = argparse.ArgumentParser(
        description="Convert Temporal-Graph timestamp BIN to TXT."
    )
    parser.add_argument("input", help="Input BIN file")
    parser.add_argument("output", help="Output TXT file")
    args = parser.parse_args()

    with open(args.input, "rb") as fin:
        header = fin.read(32)

        if len(header) != 32:
            raise ValueError("Invalid binary file: header is not 32 bytes")

        (
            num_vertices,
            num_unique_edges,
            total_updates,
            signal,
            vertex_type,
            timestamp_type,
            directed,
            weight_type,
        ) = struct.unpack("<QQQBBBBB3x", header)

        print(f"Vertices:              {num_vertices}")
        print(f"Unique directed edges: {num_unique_edges}")
        print(f"Total updates:         {total_updates}")
        print(f"Signal:                {signal}")
        print(f"Vertex type:           {vertex_type}")
        print(f"Timestamp type:        {timestamp_type}")
        print(f"Directed:              {directed}")
        print(f"Weight type:           {weight_type}")

        with open(args.output, "w") as fout:
            for _ in range(total_updates):
                data = fin.read(12)

                if len(data) != 12:
                    raise ValueError("Unexpected end of file")

                u, v, t = struct.unpack("<III", data)
                fout.write(f"{u} {v} {t}\n")

    print(f"Wrote: {args.output}")


if __name__ == "__main__":
    main()