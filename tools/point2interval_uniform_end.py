#!/usr/bin/env python3
import argparse
import gzip
import mmap
import os
import random
import struct
import sys
from dataclasses import dataclass
from typing import Iterator, Optional, Tuple

# =========================
# Binary format definitions
# =========================

DATA_TYPE_NONE   = 0
DATA_TYPE_UINT8  = 10
DATA_TYPE_UINT16 = 11
DATA_TYPE_UINT32 = 12
DATA_TYPE_UINT64 = 13
DATA_TYPE_INT8   = 20
DATA_TYPE_INT16  = 21
DATA_TYPE_INT32  = 22
DATA_TYPE_INT64  = 23
DATA_TYPE_FLOAT32 = 30
DATA_TYPE_FLOAT64 = 31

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

# little-endian; matches common x86 writes
DTYPE_STRUCT_FMT = {
    DATA_TYPE_UINT8:  "<B",
    DATA_TYPE_UINT16: "<H",
    DATA_TYPE_UINT32: "<I",
    DATA_TYPE_UINT64: "<Q",
    DATA_TYPE_INT8:   "<b",
    DATA_TYPE_INT16:  "<h",
    DATA_TYPE_INT32:  "<i",
    DATA_TYPE_INT64:  "<q",
    DATA_TYPE_FLOAT32: "<f",
    DATA_TYPE_FLOAT64: "<d",
}

INTEGER_DTYPES = {
    DATA_TYPE_UINT8, DATA_TYPE_UINT16, DATA_TYPE_UINT32, DATA_TYPE_UINT64,
    DATA_TYPE_INT8, DATA_TYPE_INT16, DATA_TYPE_INT32, DATA_TYPE_INT64,
}

HEADER_SIZE = 32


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

    # C++ layout:
    # uint64 num_vertices
    # uint64 num_unique_edges
    # uint64 total_updates
    # uint8 signal
    # uint8 vertex_id
    # uint8 timestamp
    # uint8 directed
    # uint8 weight
    # then padding up to 32 bytes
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


def _unpack_scalar(mm: mmap.mmap, offset: int, dtype_code: int):
    if dtype_code not in DTYPE_STRUCT_FMT:
        raise RuntimeError(f"Unsupported dtype code {dtype_code} ({DTYPE_NAMES.get(dtype_code, 'UNKNOWN')})")
    return struct.unpack_from(DTYPE_STRUCT_FMT[dtype_code], mm, offset)[0]


def iter_bin_signal_rows(path: str, limit: int = -1) -> Tuple[BinHeader, Iterator[Tuple[int, int, int]]]:
    """
    Return (header, iterator over (src, dst, timestamp)).

    Only supports signal graph and integer timestamps.
    Weight field is allowed but ignored.
    """
    header = read_bin_header(path)

    if not header.if_signal_graph:
        raise RuntimeError(
            f"{path}: this script only supports signal graphs (src,dst,timestamp). "
            f"Header says if_signal_graph=false, which means update records are present."
        )

    if header.vertex_id_type not in INTEGER_DTYPES:
        raise RuntimeError(
            f"{path}: vertex_id_type must be integer, got {DTYPE_NAMES.get(header.vertex_id_type, header.vertex_id_type)}"
        )

    if header.timestamp_type not in INTEGER_DTYPES:
        raise RuntimeError(
            f"{path}: timestamp_type must be integer for this script, got "
            f"{DTYPE_NAMES.get(header.timestamp_type, header.timestamp_type)}"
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
    # weight is ignored here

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


# =========================
# Text helpers
# =========================

def open_maybe_gz(path: str, mode: str = "rt"):
    if path.endswith(".gz"):
        return gzip.open(path, mode)
    return open(path, mode)

def split_line(line: str, delimiter: Optional[str]):
    if delimiter is not None:
        return line.split(delimiter)
    return line.split()

def try_parse_int(s: str):
    return int(s)

def iter_text_rows(args) -> Iterator[Tuple[int, int, int]]:
    seen = 0
    with open_maybe_gz(args.inp, "rt") as f:
        for line in f:
            if args.limit >= 0 and seen >= args.limit:
                break
            line = line.strip()
            if not line or line.startswith("#"):
                continue

            if "," in line and (args.delimiter is None or args.delimiter == ","):
                line = line.replace(",", " ")

            parts = split_line(line, args.delimiter)
            try:
                u = try_parse_int(parts[args.u_col])
                v = try_parse_int(parts[args.v_col])
                t = try_parse_int(parts[args.time_col])
            except Exception:
                continue

            seen += 1
            yield u, v, t


# =========================
# Common conversion logic
# =========================

def parse_args():
    ap = argparse.ArgumentParser(
        description=(
            "Convert point-timestamp temporal edges into interval edges (u v st ed). "
            "Supports text input (u v t) and the project's .bin signal graph format "
            "(src,dst,timestamp). "
            "For each edge/event: st=t (after optional normalization), "
            "ed is sampled uniformly from [st, min(Tmax, st + floor(a*(Tmax-Tmin)))] "
            "where Tmin/min(st) and Tmax/max(st) are computed from the input."
        )
    )
    ap.add_argument("--in", dest="inp", required=True,
                    help="input path: .txt/.txt.gz or .bin")
    ap.add_argument("--out", required=True,
                    help="output .tsv, lines: u\\tv\\tst\\ted")
    ap.add_argument("--input_format", choices=["auto", "text", "bin"], default="auto",
                    help="input format. default=auto")
    ap.add_argument("--u_col", type=int, default=0,
                    help="0-based index of u column for text input (default=0)")
    ap.add_argument("--v_col", type=int, default=1,
                    help="0-based index of v column for text input (default=1)")
    ap.add_argument("--time_col", type=int, default=2,
                    help="0-based index of time column for text input (default=2)")
    ap.add_argument("--delimiter", default=None,
                    help="delimiter for text input. default: any whitespace. use ',' for CSV-like")
    ap.add_argument("--seed", type=int, default=1,
                    help="random seed (default=1)")
    ap.add_argument("--skip_self_loops", action="store_true",
                    help="drop edges with u==v")
    ap.add_argument("--bidirectional", action="store_true",
                    help="also output reversed edges v u st ed")
    ap.add_argument("--header", action="store_true",
                    help="write header line: u v st ed")
    ap.add_argument("--limit", type=int, default=-1,
                    help="read at most this many data edges/events (-1 = all)")
    ap.add_argument("--shift_to_zero", action="store_true",
                    help="set st := st - min_t before sampling ed")
    ap.add_argument("--time_div", type=int, default=1,
                    help="after optional shift_to_zero, do st := st // time_div. default=1")
    ap.add_argument("--a", type=float, default=1.0,
                    help="cap interval length by a*(Tmax-Tmin); a in [0,1]. default=1.0")
    ap.add_argument("--print_bin_header", action="store_true",
                    help="print parsed .bin header summary to stderr")
    return ap.parse_args()


def detect_input_format(args) -> str:
    if args.input_format != "auto":
        return args.input_format
    if args.inp.endswith(".bin"):
        return "bin"
    return "text"


def get_row_iter_factory(args):
    fmt = detect_input_format(args)

    if fmt == "text":
        def factory():
            return iter_text_rows(args)
        meta = {
            "kind": "text",
            "num_vertices": None,
            "header": None,
        }
        return factory, meta

    if fmt == "bin":
        header = read_bin_header(args.inp)
        if args.print_bin_header:
            print(
                "[bin_header] "
                f"num_vertices={header.num_vertices} "
                f"num_unique_edges={header.num_unique_edges} "
                f"total_updates={header.total_updates} "
                f"if_signal_graph={header.if_signal_graph} "
                f"vertex_id_type={DTYPE_NAMES.get(header.vertex_id_type, header.vertex_id_type)} "
                f"timestamp_type={DTYPE_NAMES.get(header.timestamp_type, header.timestamp_type)} "
                f"if_directed={header.if_directed} "
                f"weight_type={DTYPE_NAMES.get(header.weight_type, header.weight_type)} "
                f"row_size={header.row_size}",
                file=sys.stderr
            )

        def factory():
            _, it = iter_bin_signal_rows(args.inp, limit=args.limit)
            return it

        meta = {
            "kind": "bin",
            "num_vertices": header.num_vertices,
            "header": header,
        }
        return factory, meta

    raise RuntimeError(f"unknown input format: {fmt}")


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

    if max_t is None or min_t is None:
        raise RuntimeError("no valid data edges found")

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

    row_iter_factory, meta = get_row_iter_factory(args)

    # Pass 1
    min_t_raw, max_t_raw, n_data = first_pass_get_minmax_t(row_iter_factory)

    def norm_time(t: int) -> int:
        if args.shift_to_zero:
            t = t - min_t_raw
        t = t // args.time_div
        return t

    Tmin = norm_time(min_t_raw)
    Tmax = norm_time(max_t_raw)

    if Tmax < Tmin:
        print(f"ERROR: normalized Tmax({Tmax}) < Tmin({Tmin})", file=sys.stderr)
        return 1

    span = Tmax - Tmin
    L_cap = int(args.a * span)

    written = 0
    dropped = 0

    with open(args.out, "wt") as fout:
        if args.header:
            fout.write("u\tv\tst\ted\n")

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

            fout.write(f"{u}\t{v}\t{st}\t{ed}\n")
            if args.bidirectional:
                fout.write(f"{v}\t{u}\t{st}\t{ed}\n")

            written += 1

    extra = ""
    if meta["kind"] == "bin" and meta["num_vertices"] is not None:
        extra = f" num_vertices={meta['num_vertices']}"

    print(
        f"[point2interval_uniform_end] "
        f"format={meta['kind']} in={args.inp} out={args.out} "
        f"data_edges={n_data} written={written} dropped={dropped} "
        f"t_raw_range=[{min_t_raw},{max_t_raw}] "
        f"shift_to_zero={args.shift_to_zero} time_div={args.time_div} "
        f"Tmin={Tmin} Tmax={Tmax} span={span} a={args.a} L_cap={L_cap} "
        f"seed={args.seed} bidir={args.bidirectional}"
        f"{extra}",
        file=sys.stderr
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
#python point2interval_uniform_end.py \
#  --in ../dataset/sx-stackoverflow.txt.gz \
#  --out ../dataset/sx-stackoverflow.iv.tsv \
#  --a 0.5 \
#  --seed 1

#python point2interval_uniform_end.py \
#  --in ../dataset/wikipedia.bin \
#  --input_format bin \
#  --out ../dataset/wikipedia.iv.tsv \
#  --a 0.5 \
##  --seed 1 \
 # --print_bin_header