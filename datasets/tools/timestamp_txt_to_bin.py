import argparse
import struct


UINT32 = 12
NONE = 0


def main():
    parser = argparse.ArgumentParser(
        description="Convert timestamp edge-list TXT to Temporal-Graph binary format."
    )
    parser.add_argument("input", help="Input TXT file: src dst timestamp")
    parser.add_argument("output", help="Output BIN file")
    args = parser.parse_args()

    num_vertices = 0
    total_updates = 0
    unique_edges = set()

    with open(args.input, "r") as fin:
        for line in fin:
            line = line.strip()

            if not line or line.startswith("#") or line.startswith("%"):
                continue

            u, v, t = map(int, line.split()[:3])

            num_vertices = max(num_vertices, u + 1, v + 1)
            total_updates += 1
            unique_edges.add((u, v))

    num_unique_edges = len(unique_edges)

    with open(args.output, "wb") as fout:
        fout.write(struct.pack(
            "<QQQBBBBB3x",
            num_vertices,
            num_unique_edges,
            total_updates,
            1,    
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

                u, v, t = map(int, line.split()[:3])

                fout.write(struct.pack("<III", u, v, t))

    print(f"Wrote: {args.output}")
    print(f"Vertices: {num_vertices}")
    print(f"Unique directed edges: {num_unique_edges}")
    print(f"Total updates: {total_updates}")


if __name__ == "__main__":
    main()