#!/usr/bin/env python3
import argparse
import mmap
import os
import random
import struct
import sys
from dataclasses import dataclass
from typing import Iterator, Tuple

# =========================
# Binary format definitions
# =========================

DATA_TYPE_NONE    = 0
DATA_TYPE_UINT8   = 10
DATA_TYPE_UINT16  = 11
DATA_TYPE_UINT32  = 12
DATA_TYPE_UINT64  = 13
DATA_TYPE_INT8    = 20
DATA_TYPE_INT16   = 21
DATA_TYPE_INT32   = 22
DATA_TYPE_INT64   = 23
DATA_TYPE_FLOAT32 = 30
DATA_TYPE_FLOAT64 = 31

UPDATE_INSERT = 0
UPDATE_DELETE = 1

HEADER_SIZE = 32

DTYPE_SIZES = {
    DATA_TYPE_NONE: 0,
    DATA_TYPE_UINT8: 1,
    DATA_TYPE_UINT16: 2,
    DATA_TYPE_UINT32: 4,
    DATA_TYPE_UINT64: 8,
    DATA_TYPE_INT8: 1,
    DATA_TYPE_INT16: 2,
    DATA_TYPE_INT32: 4,
    DATA_TYPE_INT64: 8,
    DATA_TYPE_FLOAT32: 4,
    DATA_TYPE_FLOAT64: 8,
}

DTYPE_NAMES = {
    DATA_TYPE_NONE: "NONE",
    DATA_TYPE_UINT8: "UINT8",
    DATA_TYPE_UINT16: "UINT16",
    DATA_TYPE_UINT32: "UINT32",
    DATA_TYPE_UINT64: "UINT64",
    DATA_TYPE_INT8: "INT8",
    DATA_TYPE_INT16: "INT16",
    DATA_TYPE_INT32: "INT32",
    DATA_TYPE_INT64: "INT64",
    DATA_TYPE_FLOAT32: "FLOAT32",
    DATA_TYPE_FLOAT64: "FLOAT64",
}

DTYPE_STRUCT_FMT = {
    DATA_TYPE_UINT8:   "<B",
    DATA_TYPE_UINT16:  "<H",
    DATA_TYPE_UINT32:  "<I",
    DATA_TYPE_UINT64:  "<Q",
    DATA_TYPE_INT8:    "<b",
    DATA_TYPE_INT16:   "<h",
    DATA_TYPE_INT32:   "<i",
    DATA_TYPE_INT64:   "<q",
    DATA_TYPE_FLOAT32: "<f",
    DATA_TYPE_FLOAT64: "<d",
}

INTEGER_DTYPES = {
    DATA_TYPE_UINT8, DATA_TYPE_UINT16, DATA_TYPE_UINT32, DATA_TYPE_UINT64,
    DATA_TYPE_INT8, DATA_TYPE_INT16, DATA_TYPE_INT32, DATA_TYPE_INT64,
}

DTYPE_BOUNDS = {
    DATA_TYPE_UINT8:  (0, 2**8 - 1),
    DATA_TYPE_UINT16: (0, 2**16 - 1),
    DATA_TYPE_UINT32: (0, 2**32 - 1),
    DATA_TYPE_UINT64: (0, 2**64 - 1),
    DATA_TYPE_INT8:   (-(2**7), 2**7 - 1),
    DATA_TYPE_INT16:  (-(2**15), 2**15 - 1),
    DATA_TYPE_INT32:  (-(2**31), 2**31 - 1),
    DATA_TYPE_INT64:  (-(2**63), 2**63 - 1),
}


@dataclass
class BinHeader:
    num_vertices: int
    num_unique_edges: int
    total_updates: int
    if_signal_graph: bool
    vertex_id_type: int
    timestamp_type: int
    if_directed: bool
    weight_type: int

    @property
    def row_size(self) -> int:
        size = 0
        size += 2 * DTYPE_SIZES[self.vertex_id_type]
        size += DTYPE_SIZES[self.timestamp_type]
        size += DTYPE_SIZES[self.weight_type]
        if not self.if_signal_graph:
            size += 1  # UpdateInfo
        return size


def read_bin_header(path: str) -> BinHeader:
    with open(path, "rb") as f:
        raw = f.read(HEADER_SIZE)
    if len(raw) < HEADER_SIZE:
        raise RuntimeError(f"{path}: file too small to contain a valid 32-byte header")

    # uint64, uint64, uint64, uint8, uint8, uint8, uint8, uint8, then padding to 32B
    try:
        num_vertices, num_unique_edges, total_updates, signal, vertex_id, timestamp, directed, weight = \
            struct.unpack("<QQQBBBBB", raw[:29])
    except struct.error as e:
        raise RuntimeError(f"{path}: failed to unpack header: {e}")

    return BinHeader(
        num_vertices=num_vertices,
        num_unique_edges=num_unique_edges,
        total_updates=total_updates,
        if_signal_graph=bool(signal),
        vertex_id_type=vertex_id,
        timestamp_type=timestamp,
        if_directed=bool(directed),
        weight_type=weight,
    )


def pack_header(h: BinHeader) -> bytes:
    raw = struct.pack(
        "<QQQBBBBB",
        int(h.num_vertices),
        int(h.num_unique_edges),
        int(h.total_updates),
        1 if h.if_signal_graph else 0,
        int(h.vertex_id_type),
        int(h.timestamp_type),
        1 if h.if_directed else 0,
        int(h.weight_type),
    )
    if len(raw) > HEADER_SIZE:
        raise RuntimeError("internal error: packed header exceeds 32 bytes")
    return raw + b"\x00" * (HEADER_SIZE - len(raw))


def _unpack_scalar(mm: mmap.mmap, offset: int, dtype_code: int):
    if dtype_code not in DTYPE_STRUCT_FMT:
        raise RuntimeError(f"Unsupported dtype code {dtype_code} ({DTYPE_NAMES.get(dtype_code, 'UNKNOWN')})")
    return struct.unpack_from(DTYPE_STRUCT_FMT[dtype_code], mm, offset)[0]


def _pack_scalar(value: int, dtype_code: int) -> bytes:
    if dtype_code not in DTYPE_STRUCT_FMT:
        raise RuntimeError(f"Unsupported dtype code {dtype_code} ({DTYPE_NAMES.get(dtype_code, 'UNKNOWN')})")
    lo, hi = DTYPE_BOUNDS[dtype_code]
    if not (lo <= value <= hi):
        raise RuntimeError(
            f"value {value} out of range for dtype {DTYPE_NAMES.get(dtype_code, dtype_code)} "
            f"[{lo}, {hi}]"
        )
    return struct.pack(DTYPE_STRUCT_FMT[dtype_code], value)


def iter_bin_signal_rows(path: str, limit: int = -1) -> Tuple[BinHeader, Iterator[Tuple[int, int, int]]]:
    """
    Read signal graph .bin and yield (src, dst, timestamp).
    Only supports:
      - if_signal_graph == true
      - integer vertex ids
      - integer timestamps
    Weight field, if present, is ignored.
    """
    header = read_bin_header(path)

    if not header.if_signal_graph:
        raise RuntimeError(
            f"{path}: input is not a signal graph (if_signal_graph=false). "
            f"This script only accepts (src,dst,timestamp) signal .bin."
        )

    if header.vertex_id_type not in INTEGER_DTYPES:
        raise RuntimeError(
            f"{path}: vertex_id_type must be integer, got {DTYPE_NAMES.get(header.vertex_id_type, header.vertex_id_type)}"
        )

    if header.timestamp_type not in INTEGER_DTYPES:
        raise RuntimeError(
            f"{path}: timestamp_type must be integer, got {DTYPE_NAMES.get(header.timestamp_type, header.timestamp_type)}"
        )

    row_size = header.row_size
    if row_size <= 0:
        raise RuntimeError(f"{path}: invalid row_size={row_size}")

    filesize = os.path.getsize(path)
    payload = filesize - HEADER_SIZE
    if payload < 0:
        raise RuntimeError(f"{path}: file smaller than header")

    available_rows = payload // row_size
    nrows = min(header.total_updates, available_rows)
    if limit >= 0:
        nrows = min(nrows, limit)

    src_size = DTYPE_SIZES[header.vertex_id_type]
    dst_offset = src_size
    ts_offset = src_size + src_size

    def _gen():
        with open(path, "rb") as f:
            with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as mm:
                base = HEADER_SIZE
                for i in range(nrows):
                    row_off = base + i * row_size
                    u = _unpack_scalar(mm, row_off, header.vertex_id_type)
                    v = _unpack_scalar(mm, row_off + dst_offset, header.vertex_id_type)
                    t = _unpack_scalar(mm, row_off + ts_offset, header.timestamp_type)
                    yield int(u), int(v), int(t)

    return header, _gen()


def parse_args():
    ap = argparse.ArgumentParser(
        description=(
            "Read a signal/timestamp .bin graph (src,dst,timestamp), "
            "sample an interval [st,ed] for each event exactly like the old script, "
            "then write an update-graph .bin using INSERT@st and DELETE@(ed+1)."
        )
    )
    ap.add_argument("--in", dest="inp", required=True,
                    help="input signal/timestamp .bin")
    ap.add_argument("--out", required=True,
                    help="output update-graph .bin")
    ap.add_argument("--seed", type=int, default=1,
                    help="random seed (default=1)")
    ap.add_argument("--skip_self_loops", action="store_true",
                    help="drop edges with u==v")
    ap.add_argument("--bidirectional", action="store_true",
                    help="also emit reversed edge updates")
    ap.add_argument("--limit", type=int, default=-1,
                    help="read at most this many signal events (-1 = all)")
    ap.add_argument("--shift_to_zero", action="store_true",
                    help="set st := st - min_t before sampling ed")
    ap.add_argument("--time_div", type=int, default=1,
                    help="after optional shift_to_zero, do st := st // time_div")
    ap.add_argument("--a", type=float, default=1.0,
                    help="ed is sampled uniformly from [st, min(Tmax, st + floor(a*(Tmax-Tmin)))]")
    ap.add_argument("--print_bin_header", action="store_true",
                    help="print parsed input header to stderr")
    ap.add_argument("--exact_unique_edges", action="store_true",
                    help="compute exact num_unique_edges for output header (can use a lot of memory)")
    return ap.parse_args()


def first_pass_get_minmax_t(row_iter_factory):
    min_t = None
    max_t = None
    n_data = 0

    for _, _, t in row_iter_factory():
        if min_t is None or t < min_t:
            min_t = t
        if max_t is None or t > max_t:
            max_t = t
        n_data += 1

    if min_t is None or max_t is None:
        raise RuntimeError("no valid input events found")

    return int(min_t), int(max_t), int(n_data)


def main():
    args = parse_args()
    rng = random.Random(args.seed)

    if args.time_div <= 0:
        print("ERROR: --time_div must be > 0", file=sys.stderr)
        return 1
    if not (0.0 <= args.a <= 1.0):
        print("ERROR: --a must be in [0,1]", file=sys.stderr)
        return 1

    in_header = read_bin_header(args.inp)
    if args.print_bin_header:
        print(
            "[bin_header] "
            f"num_vertices={in_header.num_vertices} "
            f"num_unique_edges={in_header.num_unique_edges} "
            f"total_updates={in_header.total_updates} "
            f"if_signal_graph={in_header.if_signal_graph} "
            f"vertex_id_type={DTYPE_NAMES.get(in_header.vertex_id_type, in_header.vertex_id_type)} "
            f"timestamp_type={DTYPE_NAMES.get(in_header.timestamp_type, in_header.timestamp_type)} "
            f"if_directed={in_header.if_directed} "
            f"weight_type={DTYPE_NAMES.get(in_header.weight_type, in_header.weight_type)} "
            f"row_size={in_header.row_size}",
            file=sys.stderr
        )

    def row_iter_factory():
        _, it = iter_bin_signal_rows(args.inp, limit=args.limit)
        return it

    # Pass 1: get raw min/max timestamp
    min_t_raw, max_t_raw, n_data = first_pass_get_minmax_t(row_iter_factory)

    def norm_time(t: int) -> int:
        if args.shift_to_zero:
            t = t - min_t_raw
        t = t // args.time_div
        return int(t)

    Tmin = norm_time(min_t_raw)
    Tmax = norm_time(max_t_raw)
    if Tmax < Tmin:
        print(f"ERROR: normalized Tmax({Tmax}) < Tmin({Tmin})", file=sys.stderr)
        return 1

    span = Tmax - Tmin
    L_cap = int(args.a * span)

    # Need DELETE@(ed+1), so output timestamp type must hold Tmax+1 if needed.
    ts_lo, ts_hi = DTYPE_BOUNDS[in_header.timestamp_type]
    if Tmax + 1 > ts_hi:
        print(
            f"ERROR: output needs DELETE timestamp ed+1, but Tmax+1={Tmax+1} exceeds "
            f"{DTYPE_NAMES.get(in_header.timestamp_type, in_header.timestamp_type)} max={ts_hi}. "
            f"Try using --shift_to_zero and/or --time_div.",
            file=sys.stderr
        )
        return 1

    # Output header:
    # - signal_graph = false
    # - weight_type = NONE
    # - vertex/timestamp type inherited from input
    # - total_updates and num_unique_edges patched after streaming write
    out_header = BinHeader(
        num_vertices=in_header.num_vertices,
        num_unique_edges=0,
        total_updates=0,
        if_signal_graph=False,
        vertex_id_type=in_header.vertex_id_type,
        timestamp_type=in_header.timestamp_type,
        if_directed=(False if args.bidirectional else in_header.if_directed),
        weight_type=DATA_TYPE_NONE,
    )

    row_updates_written = 0   # number of update records
    intervals_written = 0     # number of generated intervals before bidir expansion
    dropped = 0

    unique_edges = set() if args.exact_unique_edges else None

    with open(args.out, "wb") as fout:
        # placeholder header
        fout.write(b"\x00" * HEADER_SIZE)

        for u, v, t_raw in row_iter_factory():
            if args.skip_self_loops and u == v:
                dropped += 1
                continue

            st = norm_time(t_raw)
            if st < Tmin or st > Tmax:
                dropped += 1
                continue

            ed_hi = st + L_cap
            if ed_hi > Tmax:
                ed_hi = Tmax
            if ed_hi < st:
                ed_hi = st

            ed = rng.randint(st, ed_hi)
            delete_ts = ed + 1  # closed interval [st, ed] -> DELETE at ed+1

            def emit_one(s: int, d: int):
                nonlocal row_updates_written
                if unique_edges is not None:
                    unique_edges.add((s, d))

                # INSERT row
                fout.write(_pack_scalar(s, out_header.vertex_id_type))
                fout.write(_pack_scalar(d, out_header.vertex_id_type))
                fout.write(_pack_scalar(st, out_header.timestamp_type))
                fout.write(struct.pack("<B", UPDATE_INSERT))
                row_updates_written += 1

                # DELETE row
                fout.write(_pack_scalar(s, out_header.vertex_id_type))
                fout.write(_pack_scalar(d, out_header.vertex_id_type))
                fout.write(_pack_scalar(delete_ts, out_header.timestamp_type))
                fout.write(struct.pack("<B", UPDATE_DELETE))
                row_updates_written += 1

            emit_one(u, v)
            if args.bidirectional:
                emit_one(v, u)

            intervals_written += 1

        # patch header
        out_header.total_updates = row_updates_written

        if unique_edges is not None:
            out_header.num_unique_edges = len(unique_edges)
        else:
            # cheap path: exact when structure is preserved, otherwise keep input count as a best effort
            if not args.bidirectional and not args.skip_self_loops:
                out_header.num_unique_edges = in_header.num_unique_edges
            else:
                out_header.num_unique_edges = in_header.num_unique_edges
                print(
                    "WARNING: output num_unique_edges in header is preserved from input and may be inexact "
                    "because --bidirectional or --skip_self_loops changed the edge set. "
                    "Use --exact_unique_edges for an exact count.",
                    file=sys.stderr
                )

        fout.seek(0)
        fout.write(pack_header(out_header))

    print(
        f"[timestamp_bin_to_update_bin] "
        f"in={args.inp} out={args.out} "
        f"input_events={n_data} intervals_written={intervals_written} dropped={dropped} "
        f"output_updates={row_updates_written} "
        f"t_raw_range=[{min_t_raw},{max_t_raw}] "
        f"shift_to_zero={args.shift_to_zero} time_div={args.time_div} "
        f"Tmin={Tmin} Tmax={Tmax} span={span} a={args.a} L_cap={L_cap} "
        f"seed={args.seed} bidir={args.bidirectional} "
        f"out_num_vertices={out_header.num_vertices} "
        f"out_num_unique_edges={out_header.num_unique_edges} "
        f"out_if_directed={out_header.if_directed} "
        f"out_vertex_id_type={DTYPE_NAMES.get(out_header.vertex_id_type, out_header.vertex_id_type)} "
        f"out_timestamp_type={DTYPE_NAMES.get(out_header.timestamp_type, out_header.timestamp_type)} "
        f"out_weight_type={DTYPE_NAMES.get(out_header.weight_type, out_header.weight_type)}",
        file=sys.stderr
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())



#python point2interval_uniform.py \
#  --in /data/phwang/dataset/signal_graphs/soc-bitcoin.bin\
##  --out /data/phwang/dataset/soc-bitcoin1.bin \
#  --a 1 \
#  --seed 1 \
#  --print_bin_header