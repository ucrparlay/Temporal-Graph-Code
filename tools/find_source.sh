#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
  echo "Usage: ./find_source.sh INPUT_BIN [incident|out|in] [THREADS] [SORT_MEM] [TOPK]" >&2
  exit 1
fi

INPUT_BIN="$1"
MODE="${2:-incident}"
THREADS="${3:-$(nproc)}"
SORT_MEM="${4:-50%}"
TOPK="${5:-10}"

TMPDIR_BASE="${TMPDIR:-/tmp}"
WORKDIR="$(mktemp -d "${TMPDIR_BASE%/}/find_source_fixed.XXXXXX")"
trap 'rm -rf "$WORKDIR"' EXIT

VERTS_TXT="$WORKDIR/verts.txt"
COUNT_TXT="$WORKDIR/counts.tsv"
META_TXT="$WORKDIR/meta.txt"

echo "[1/3] extracting endpoint stream from binary..." >&2

python3 - "$INPUT_BIN" "$MODE" > "$VERTS_TXT" 2> "$META_TXT" <<'PY'
import mmap
import os
import struct
import sys
from dataclasses import dataclass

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
        sz = 0
        sz += 2 * DTYPE_SIZES[self.vertex_id_type]
        sz += DTYPE_SIZES[self.timestamp_type]
        sz += DTYPE_SIZES[self.weight_type]
        if not self.if_signal_graph:
            sz += 1
        return sz

def read_bin_header(path: str) -> BinHeader:
    with open(path, "rb") as f:
        raw = f.read(HEADER_SIZE)
    if len(raw) < HEADER_SIZE:
        raise RuntimeError(f"{path}: file too small")

    num_vertices, num_unique_edges, total_updates, signal, vertex_id, timestamp, directed, weight = \
        struct.unpack("<QQQBBBBB", raw[:29])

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

def unpack_scalar(mm: mmap.mmap, offset: int, dtype_code: int):
    fmt = DTYPE_STRUCT_FMT[dtype_code]
    return struct.unpack_from(fmt, mm, offset)[0]

inp = sys.argv[1]
mode = sys.argv[2]

if mode not in ("incident", "out", "in"):
    raise RuntimeError("mode must be incident/out/in")

h = read_bin_header(inp)
if h.vertex_id_type not in INTEGER_DTYPES:
    raise RuntimeError(f"vertex id type must be integer, got {DTYPE_NAMES.get(h.vertex_id_type, h.vertex_id_type)}")

row_size = h.row_size
src_size = DTYPE_SIZES[h.vertex_id_type]
dst_offset = src_size
ts_offset = src_size + src_size
weight_offset = ts_offset + DTYPE_SIZES[h.timestamp_type]
info_offset = weight_offset + DTYPE_SIZES[h.weight_type]

filesize = os.path.getsize(inp)
payload = filesize - HEADER_SIZE
available_rows = payload // row_size
nrows = min(h.total_updates, available_rows)

kind = "signal" if h.if_signal_graph else "update"

print(f"input={inp}", file=sys.stderr)
print(f"kind={kind}", file=sys.stderr)
print(f"num_vertices={h.num_vertices}", file=sys.stderr)
print(f"num_unique_edges_header={h.num_unique_edges}", file=sys.stderr)
print(f"total_rows_header={h.total_updates}", file=sys.stderr)
print(f"rows_scanned={nrows}", file=sys.stderr)
print(f"vertex_id_type={DTYPE_NAMES.get(h.vertex_id_type, h.vertex_id_type)}", file=sys.stderr)
print(f"timestamp_type={DTYPE_NAMES.get(h.timestamp_type, h.timestamp_type)}", file=sys.stderr)
print(f"weight_type={DTYPE_NAMES.get(h.weight_type, h.weight_type)}", file=sys.stderr)
print(f"if_directed={h.if_directed}", file=sys.stderr)
print(f"count_semantics={'all_rows' if h.if_signal_graph else 'insert_only'}", file=sys.stderr)

out = sys.stdout
with open(inp, "rb") as f:
    with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as mm:
        base = HEADER_SIZE
        for i in range(nrows):
            off = base + i * row_size
            u = int(unpack_scalar(mm, off, h.vertex_id_type))
            v = int(unpack_scalar(mm, off + dst_offset, h.vertex_id_type))

            if not h.if_signal_graph:
                op = mm[off + info_offset]
                if op != UPDATE_INSERT:
                    continue

            if mode == "incident":
                out.write(f"{u}\n")
                if v != u:
                    out.write(f"{v}\n")
            elif mode == "out":
                out.write(f"{u}\n")
            else:
                out.write(f"{v}\n")
PY

echo "[2/3] parallel sort + count..." >&2

LC_ALL=C sort --parallel="$THREADS" -S "$SORT_MEM" -T "$WORKDIR" -n "$VERTS_TXT" > "$WORKDIR/verts.sorted"
uniq -c "$WORKDIR/verts.sorted" > "$WORKDIR/verts.counted"
awk '{print $2 "\t" $1}' "$WORKDIR/verts.counted" > "$WORKDIR/counts.raw.tsv"
LC_ALL=C sort -t "$(printf '\t')" --parallel="$THREADS" -S "$SORT_MEM" -T "$WORKDIR" -k2,2nr -k1,1n "$WORKDIR/counts.raw.tsv" > "$COUNT_TXT"

echo "[3/3] reporting..." >&2

cat "$META_TXT"
echo "mode=$MODE"
echo "threads=$THREADS"
echo "sort_mem=$SORT_MEM"
echo "workdir=$WORKDIR"
echo

if [[ ! -s "$COUNT_TXT" ]]; then
  echo "No edges found."
  exit 0
fi

MAX_VERTEX="$(awk -F'\t' 'NR==1{print $1}' "$COUNT_TXT")"
MAX_DEGREE="$(awk -F'\t' 'NR==1{print $2}' "$COUNT_TXT")"

echo "max_vertex=$MAX_VERTEX"
echo "max_degree=$MAX_DEGREE"
echo
echo "top_${TOPK}:"
head -n "$TOPK" "$COUNT_TXT" | awk -F'\t' '{printf "%d\tvertex=%s\tdegree=%s\n", NR, $1, $2}'