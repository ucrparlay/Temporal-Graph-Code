import argparse
import os
import struct


INSERT = 0
DELETE = 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--drop-self-loops", action="store_true")
    parser.add_argument("--make-bidirectional", action="store_true")
    parser.add_argument("--tmax", type=int, default=0)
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

        payload_size = os.path.getsize(args.input) - 32

        if total_updates == 0:
            raise ValueError("Dataset has 0 updates")

        record_size = payload_size // total_updates

        if payload_size % total_updates != 0:
            raise ValueError("Invalid binary payload size")

        if record_size == 13:
            record_format = "<IIBI"
        elif record_size == 16:
            record_format = "<IIB3xI"
        else:
            raise ValueError(
                f"Unsupported update record size: {record_size} bytes"
            )

        updates = []

        for _ in range(total_updates):
            data = fin.read(record_size)

            if len(data) != record_size:
                raise ValueError("Unexpected end of file")

            u, v, op, ts = struct.unpack(record_format, data)
            updates.append((u, v, op, ts))

    if not updates:
        raise ValueError("Dataset has 0 updates")

    min_ts = min(x[3] for x in updates)
    max_ts = max(x[3] for x in updates)

    tmax = args.tmax if args.tmax > 0 else max_ts + 1

    updates.sort(key=lambda x: (x[0], x[1], x[3]))

    with open(args.output, "w") as fout:

        def emit(u, v, st, ed):
            if args.drop_self_loops and u == v:
                return

            if st > ed or st >= tmax:
                return

            ed = min(ed, tmax - 1)

            if st > ed:
                return

            fout.write(f"{u} {v} {st} {ed}\n")

            if args.make_bidirectional:
                fout.write(f"{v} {u} {st} {ed}\n")

        cur_u = None
        cur_v = None
        active = False
        cur_st = 0

        for u, v, op, ts in updates:

            if cur_u is None or u != cur_u or v != cur_v:
                if active:
                    emit(cur_u, cur_v, cur_st, tmax - 1)

                cur_u = u
                cur_v = v
                active = False

            if op == INSERT:
                if not active:
                    active = True
                    cur_st = ts

            else:
                if active:
                    ed = 0 if ts == 0 else ts - 1
                    emit(cur_u, cur_v, cur_st, ed)
                    active = False

        if active:
            emit(cur_u, cur_v, cur_st, tmax - 1)

    print(f"Vertices:      {num_vertices}")
    print(f"Updates:       {total_updates}")
    print(f"Timestamp:     [{min_ts}, {max_ts}]")
    print(f"tmax:          {tmax}")
    print(f"Record size:   {record_size}")
    print(f"Wrote:         {args.output}")


if __name__ == "__main__":
    main()