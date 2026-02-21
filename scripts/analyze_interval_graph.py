#!/usr/bin/env python3
# -*- coding: utf-8 -*-

import argparse
import mmap
import os
import struct
import time
from dataclasses import dataclass
from typing import Tuple, Optional

import numpy as np


# ---------------- IO.h compatible header parsing ----------------

DT_NONE = 0
DT_UINT8 = 10
DT_UINT16 = 11
DT_UINT32 = 12
DT_UINT64 = 13
DT_INT8 = 20
DT_INT16 = 21
DT_INT32 = 22
DT_INT64 = 23
DT_FLOAT32 = 30
DT_FLOAT64 = 31


def dtype_size(dt: int) -> int:
    if dt == DT_NONE:
        return 0
    if dt in (DT_UINT8, DT_INT8):
        return 1
    if dt in (DT_UINT16, DT_INT16):
        return 2
    if dt in (DT_UINT32, DT_INT32, DT_FLOAT32):
        return 4
    if dt in (DT_UINT64, DT_INT64, DT_FLOAT64):
        return 8
    raise ValueError(f"unknown DataType={dt}")


def dtype_to_np(dt: int) -> np.dtype:
    if dt == DT_UINT8:
        return np.dtype("<u1")
    if dt == DT_UINT16:
        return np.dtype("<u2")
    if dt == DT_UINT32:
        return np.dtype("<u4")
    if dt == DT_UINT64:
        return np.dtype("<u8")
    if dt == DT_INT8:
        return np.dtype("<i1")
    if dt == DT_INT16:
        return np.dtype("<i2")
    if dt == DT_INT32:
        return np.dtype("<i4")
    if dt == DT_INT64:
        return np.dtype("<i8")
    if dt == DT_FLOAT32:
        return np.dtype("<f4")
    if dt == DT_FLOAT64:
        return np.dtype("<f8")
    if dt == DT_NONE:
        # io.h: NONE -> i(row index), 我们这里仅在 timestamp NONE 时用 arange 处理
        return np.dtype("<u8")
    raise ValueError(f"unknown DataType={dt}")


@dataclass
class GraphHeader:
    num_vertices: int
    num_unique_edges: int
    total_updates: int
    if_signal_graph: bool
    vertex_id_type: int
    timestamp_type: int
    if_directed: bool
    weight_type: int


HEADER_SIZE = 32


def read_header(mm: mmap.mmap) -> GraphHeader:
    num_vertices = struct.unpack_from("<Q", mm, 0)[0]
    num_unique_edges = struct.unpack_from("<Q", mm, 8)[0]
    total_updates = struct.unpack_from("<Q", mm, 16)[0]
    signal = struct.unpack_from("<B", mm, 24)[0]
    vertex_id = struct.unpack_from("<B", mm, 25)[0]
    timestamp = struct.unpack_from("<B", mm, 26)[0]
    directed = struct.unpack_from("<B", mm, 27)[0]
    weight = struct.unpack_from("<B", mm, 28)[0]
    return GraphHeader(
        num_vertices=int(num_vertices),
        num_unique_edges=int(num_unique_edges),
        total_updates=int(total_updates),
        if_signal_graph=bool(signal),
        vertex_id_type=int(vertex_id),
        timestamp_type=int(timestamp),
        if_directed=bool(directed),
        weight_type=int(weight),
    )


def compute_row_layout(h: GraphHeader) -> Tuple[int, int, int, int, int]:
    vid_sz = dtype_size(h.vertex_id_type)
    ts_sz = dtype_size(h.timestamp_type)
    w_sz = dtype_size(h.weight_type)

    src_off = 0
    dst_off = src_off + vid_sz
    ts_off = dst_off + vid_sz
    weight_off = ts_off + ts_sz
    info_off = weight_off + w_sz

    row_size = 2 * vid_sz + ts_sz + w_sz + (0 if h.if_signal_graph else 1)
    return row_size, src_off, dst_off, ts_off, info_off


# UpdateInfo in io.h: INSERT=0, DELETE=1
INS = 0
DEL = 1


# ---------------- stats aggregators ----------------

@dataclass
class IntervalStats:
    count: int = 0
    total_len: int = 0
    min_len: int = (1 << 60)
    max_len: int = 0

    def add(self, L: int):
        self.count += 1
        self.total_len += int(L)
        if L < self.min_len:
            self.min_len = int(L)
        if L > self.max_len:
            self.max_len = int(L)


def print_percentiles(name: str, arr: np.ndarray, ps=(50, 90, 95, 99)):
    if arr.size == 0:
        print(f"{name}: empty")
        return
    qs = np.percentile(arr, ps)
    s = ", ".join([f"p{p}={q:.3f}" for p, q in zip(ps, qs)])
    print(f"{name}: {s}")


def ensure_dir(p: str):
    os.makedirs(p, exist_ok=True)


# ---------------- FAST pass1: vectorized bucketize ----------------

REC_DTYPE = np.dtype(
    {
        "names": ("u", "v", "op", "ts"),
        "formats": ("<u4", "<u4", "i1", "<u4"),
        "offsets": (0, 4, 8, 9),
        "itemsize": 13,
    }
)


def _build_row_view_dtype(h: GraphHeader, row_size: int, src_off: int, dst_off: int, ts_off: int, info_off: int):
    vid_np = dtype_to_np(h.vertex_id_type)
    if h.timestamp_type == DT_NONE:
        ts_np = np.dtype("<u8")  # placeholder, 实际用 arange
    else:
        ts_np = dtype_to_np(h.timestamp_type)

    # 注意：info 是 1 byte（只有非 signal_graph 才有）
    names = ["u", "v"]
    formats = [vid_np, vid_np]
    offsets = [src_off, dst_off]

    if h.timestamp_type != DT_NONE:
        names.append("ts")
        formats.append(ts_np)
        offsets.append(ts_off)

    if not h.if_signal_graph:
        names.append("op")
        formats.append(np.dtype("<u1"))
        offsets.append(info_off)

    return np.dtype({"names": names, "formats": formats, "offsets": offsets, "itemsize": row_size})

def pass1_bucketize_fast(
    bin_path: str,
    tmp_dir: str,
    K: int,
    chunk_rows: int = 2_000_000,
    report_every_rows: int = 10_000_000,
):
    ensure_dir(tmp_dir)
    bucket_paths = [os.path.join(tmp_dir, f"bucket_{i:04d}.bin") for i in range(K)]
    fps = [open(p, "wb", buffering=16 * 1024 * 1024) for p in bucket_paths]

    min_ts = None
    max_ts = None

    with open(bin_path, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        try:
            h = read_header(mm)
            row_size, src_off, dst_off, ts_off, info_off = compute_row_layout(h)

            print("[header]")
            print(f"  num_vertices={h.num_vertices}")
            print(f"  num_unique_edges={h.num_unique_edges}")
            print(f"  total_updates={h.total_updates}")
            print(f"  if_signal_graph={h.if_signal_graph}")
            print(f"  vertex_id_type={h.vertex_id_type} (bytes={dtype_size(h.vertex_id_type)})")
            print(f"  timestamp_type={h.timestamp_type} (bytes={dtype_size(h.timestamp_type)})")
            print(f"  weight_type={h.weight_type} (bytes={dtype_size(h.weight_type)})")
            print(f"  if_directed={h.if_directed}")
            print(f"[layout] row_size={row_size} header_size={HEADER_SIZE}")

            data_bytes = mm.size() - HEADER_SIZE
            if data_bytes < 0 or data_bytes % row_size != 0:
                print(f"[warn] data_bytes={data_bytes} not divisible by row_size={row_size} (but continuing)")
            total_rows = min(h.total_updates, data_bytes // row_size)

            row_view_dtype = _build_row_view_dtype(h, row_size, src_off, dst_off, ts_off, info_off)

            pow2 = (K & (K - 1)) == 0
            mask = K - 1

            t0 = time.time()
            base_idx = 0
            while base_idx < total_rows:
                end_idx = min(total_rows, base_idx + chunk_rows)
                cnt = end_idx - base_idx

                # ---- per-chunk view: NO global rows ----
                byte_lo = HEADER_SIZE + base_idx * row_size
                byte_hi = byte_lo + cnt * row_size
                raw = memoryview(mm)[byte_lo:byte_hi]
                chunk = np.frombuffer(raw, dtype=row_view_dtype, count=cnt)

                u = chunk["u"].astype(np.uint64, copy=False)
                v = chunk["v"].astype(np.uint64, copy=False)

                if h.timestamp_type == DT_NONE:
                    ts = np.arange(base_idx, end_idx, dtype=np.uint64)
                else:
                    ts = chunk["ts"].astype(np.uint64, copy=False)

                if h.if_signal_graph:
                    op = np.zeros(cnt, dtype=np.int8)
                else:
                    op = chunk["op"].astype(np.int8, copy=False)

                a = np.minimum(u, v).astype(np.uint32, copy=False)
                b = np.maximum(u, v).astype(np.uint32, copy=False)
                ts_u32 = ts.astype(np.uint32, copy=False)

                # ts min/max (use chunk min/max, avoid per-row Python)
                if cnt:
                    cmin = int(ts.min())
                    cmax = int(ts.max())
                    if min_ts is None or cmin < min_ts:
                        min_ts = cmin
                    if max_ts is None or cmax > max_ts:
                        max_ts = cmax

                key = (a.astype(np.uint64) * 1315423911 + b.astype(np.uint64) * 2654435761) & 0xFFFFFFFFFFFFFFFF
                if pow2:
                    bid = (key & mask).astype(np.int32, copy=False)
                else:
                    bid = (key % K).astype(np.int32, copy=False)

                order = np.argsort(bid, kind="stable")
                bid_s = bid[order]

                rec = np.empty(order.size, dtype=REC_DTYPE)
                rec["u"] = a[order]
                rec["v"] = b[order]
                rec["op"] = op[order]
                rec["ts"] = ts_u32[order]

                if bid_s.size:
                    cuts = np.flatnonzero(bid_s[1:] != bid_s[:-1]) + 1
                    starts = np.concatenate(([0], cuts))
                    ends = np.concatenate((cuts, [bid_s.size]))
                    for s, e in zip(starts, ends):
                        bkt = int(bid_s[s])
                        fps[bkt].write(rec[s:e].tobytes())

                base_idx = end_idx
                if report_every_rows and base_idx % report_every_rows == 0:
                    dt = time.time() - t0
                    rate = base_idx / max(dt, 1e-9)
                    print(f"[pass1] {base_idx}/{total_rows} rows, {rate/1e6:.2f} Mrows/s, ts=[{min_ts},{max_ts}]")

                # ---- CRITICAL: drop all exported views for this chunk ----
                # (raw/chunk/u/v/... all may reference mmap; ensure no refs survive)
                del rec, bid_s, order, bid, key, ts_u32, a, b, op, ts, u, v, chunk, raw

            # loop ends: nothing should reference mmap now
        finally:
            mm.close()

    for fp in fps:
        fp.flush()
        fp.close()

    print(f"[pass1 done] rows={total_rows} ts_min={min_ts} ts_max={max_ts}")
    return h, bucket_paths, int(min_ts), int(max_ts), total_rows

# ---------------- pass2 (degree vectorized + faster grouping) ----------------

def process_bucket_fast(
    path: str,
    n_vertices: int,
    ts_min: int,
    ts_max: int,
    time_bins: int,
    deg: np.ndarray,
    interval_stats: IntervalStats,
    ratio_samples: list,
    cover_diff: np.ndarray,
    sample_edges: int = 0,
):
    if os.path.getsize(path) == 0:
        return

    data = np.fromfile(path, dtype=REC_DTYPE)
    if data.size == 0:
        return

    # sort by (u,v,ts)
    order = np.lexsort((data["ts"], data["v"], data["u"]))
    data = data[order]

    u_arr = data["u"]
    v_arr = data["v"]
    ts_arr = data["ts"].astype(np.int64, copy=False)
    op_arr = data["op"].astype(np.int8, copy=False)

    m = data.size
    if m == 0:
        return

    # group boundaries by (u,v)
    du = (u_arr[1:] != u_arr[:-1]) | (v_arr[1:] != v_arr[:-1])
    cuts = np.flatnonzero(du) + 1
    starts = np.concatenate(([0], cuts))
    ends = np.concatenate((cuts, [m]))

    # ---- degree: vectorized over unique edges
    uu = u_arr[starts]
    vv = v_arr[starts]
    mask_ok = (uu < n_vertices) & (vv < n_vertices) & (uu != vv)
    uu_ok = uu[mask_ok]
    vv_ok = vv[mask_ok]
    if uu_ok.size:
        np.add.at(deg, uu_ok, 1)
        np.add.at(deg, vv_ok, 1)

    # ---- interval reconstruction: still per edge, but tighter loop
    T0 = int(ts_min)
    T1 = int(ts_max)
    span = max(1, T1 - T0 + 1)
    tb = int(time_bins)
    cover_size = cover_diff.size

    def t2bin(t: int) -> int:
        x = (t - T0) * tb // span
        if x < 0:
            return 0
        if x >= tb:
            return tb - 1
        return int(x)

    add_interval = interval_stats.add
    cov = cover_diff
    rs_append = ratio_samples.append if sample_edges != 0 else None

    for s, e in zip(starts, ends):
        # slice for this edge
        ops = op_arr[s:e]
        tss = ts_arr[s:e]
        if ops.size == 0:
            continue

        # compress consecutive same op (mask)
        if ops.size > 1:
            keep = np.empty(ops.size, dtype=bool)
            keep[0] = True
            keep[1:] = ops[1:] != ops[:-1]
            ops = ops[keep]
            tss = tss[keep]

        active = False
        cur_st = 0

        for op, t in zip(ops, tss):
            opi = int(op)
            ti = int(t)
            if opi == INS:
                if not active:
                    active = True
                    cur_st = ti
            else:
                if active:
                    ed = ti - 1 if ti > 0 else 0
                    if ed >= cur_st:
                        L = ed - cur_st + 1
                        add_interval(L)
                        b0 = t2bin(cur_st)
                        b1 = t2bin(ed)
                        cov[b0] += 1
                        if b1 + 1 < cover_size:
                            cov[b1 + 1] -= 1
                        if rs_append is not None:
                            rs_append(L / span)
                    active = False

        if active:
            ed = T1
            if ed >= cur_st:
                L = ed - cur_st + 1
                add_interval(L)
                b0 = t2bin(cur_st)
                b1 = t2bin(ed)
                cov[b0] += 1
                if b1 + 1 < cover_size:
                    cov[b1 + 1] -= 1
                if rs_append is not None:
                    rs_append(L / span)


def pass2_analyze_fast(
    bucket_paths,
    header: GraphHeader,
    ts_min: int,
    ts_max: int,
    time_bins: int,
    sample_edges: int = 0,
    report_every_buckets: int = 8,
):
    n = header.num_vertices
    deg = np.zeros(n, dtype=np.uint32)

    interval_stats = IntervalStats()
    ratio_samples = []
    cover_diff = np.zeros(time_bins + 1, dtype=np.int64)

    t0 = time.time()
    for bi, p in enumerate(bucket_paths):
        process_bucket_fast(
            p,
            n,
            ts_min,
            ts_max,
            time_bins,
            deg,
            interval_stats,
            ratio_samples,
            cover_diff,
            sample_edges=sample_edges,
        )
        if report_every_buckets and (bi + 1) % report_every_buckets == 0:
            dt = time.time() - t0
            print(f"[pass2] buckets {bi+1}/{len(bucket_paths)} done, elapsed={dt:.1f}s, intervals={interval_stats.count}")

    cover = np.cumsum(cover_diff[:-1])
    if interval_stats.count > 0:
        cover_pct = cover / interval_stats.count
    else:
        cover_pct = cover.astype(np.float64)

    return deg, interval_stats, np.array(ratio_samples, dtype=np.float64), cover, cover_pct


# ---------------- summarize ----------------

def summarize(
    deg: np.ndarray,
    interval_stats: IntervalStats,
    ratio_samples: np.ndarray,
    cover: np.ndarray,
    cover_pct: np.ndarray,
    ts_min: int,
    ts_max: int,
    time_bins: int,
    out_prefix: str = "interval_graph",
):
    n = deg.size
    m_unique_est = int(deg.sum() // 2)

    print("\n===== SUMMARY =====")
    print(f"[undirected unique edges] ~{m_unique_est} (from degrees)")

    print(f"[degree] n={n}")
    print(f"  min={int(deg.min())} max={int(deg.max())} mean={deg.mean():.3f}")
    print_percentiles("  degree percentiles", deg.astype(np.float64), ps=(50, 90, 95, 99, 99.9))

    print(f"[time window] ts_min={ts_min} ts_max={ts_max} span={ts_max-ts_min+1}")

    if interval_stats.count == 0:
        print("[intervals] none reconstructed (check update format / ops)")
    else:
        avg_len = interval_stats.total_len / interval_stats.count
        print(f"[intervals] count={interval_stats.count}")
        print(f"  len: min={interval_stats.min_len} max={interval_stats.max_len} mean={avg_len:.3f}")

    if ratio_samples.size > 0:
        print_percentiles("[len/span] percentiles", ratio_samples, ps=(50, 90, 95, 99))

    print(f"[coverage over time bins] bins={time_bins}")
    print(f"  cover_count: min={int(cover.min())} max={int(cover.max())} mean={cover.mean():.3f}")
    if interval_stats.count > 0:
        print(f"  cover_pct: min={cover_pct.min():.6f} max={cover_pct.max():.6f} mean={cover_pct.mean():.6f}")

    span = max(1, ts_max - ts_min + 1)
    xs = (np.arange(time_bins) + 0.5) * span / time_bins + ts_min
    out_csv = out_prefix + "_coverage.csv"
    with open(out_csv, "w") as f:
        f.write("t,cover_count,cover_pct\n")
        for t, c, p in zip(xs, cover, cover_pct):
            f.write(f"{t:.3f},{int(c)},{float(p)}\n")
    print(f"[write] coverage curve -> {out_csv}")

    out_deg = out_prefix + "_degrees.npy"
    np.save(out_deg, deg)
    print(f"[write] degrees array -> {out_deg}")


# ---------------- main ----------------

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bin", help="path to .bin")
    ap.add_argument("--tmp_dir", default="/dev/shm/iv_anlz", help="directory for bucket files")
    ap.add_argument("--K", type=int, default=256, help="number of buckets (power of 2 recommended)")
    ap.add_argument("--time_bins", type=int, default=4000, help="bins for coverage curve")
    ap.add_argument("--keep_tmp", action="store_true", help="do not delete bucket files")
    ap.add_argument(
        "--sample_edges",
        type=int,
        default=0,
        help="if >0, store ratio samples (may be large). 0 disables storing (still computes min/max/mean len).",
    )
    ap.add_argument("--out_prefix", default="interval_graph", help="output file prefix")

    # perf knobs
    ap.add_argument("--chunk_rows", type=int, default=2_000_000, help="pass1 chunk rows")
    ap.add_argument("--report_every_rows", type=int, default=10_000_000, help="pass1 report interval (rows)")
    ap.add_argument("--report_every_buckets", type=int, default=8, help="pass2 report interval (buckets)")

    args = ap.parse_args()

    if args.K <= 0:
        raise SystemExit("--K must be > 0")
    if args.time_bins <= 10:
        raise SystemExit("--time_bins too small")

    ensure_dir(args.tmp_dir)

    print(f"[input] {args.bin}")
    print(f"[tmp] {args.tmp_dir}  K={args.K}  time_bins={args.time_bins}")

    t0 = time.time()
    header, bucket_paths, ts_min, ts_max, total_rows = pass1_bucketize_fast(
        args.bin,
        args.tmp_dir,
        args.K,
        chunk_rows=args.chunk_rows,
        report_every_rows=args.report_every_rows,
    )
    t1 = time.time()
    print(f"[time] pass1={t1-t0:.2f}s  (~{total_rows/(t1-t0+1e-9)/1e6:.2f} Mrows/s)")

    deg, istat, ratio_samples, cover, cover_pct = pass2_analyze_fast(
        bucket_paths,
        header,
        ts_min,
        ts_max,
        args.time_bins,
        sample_edges=args.sample_edges,
        report_every_buckets=args.report_every_buckets,
    )
    t2 = time.time()
    print(f"[time] pass2={t2-t1:.2f}s")

    summarize(deg, istat, ratio_samples, cover, cover_pct, ts_min, ts_max, args.time_bins, out_prefix=args.out_prefix)

    if not args.keep_tmp:
        for p in bucket_paths:
            try:
                os.remove(p)
            except OSError:
                pass
        try:
            os.rmdir(args.tmp_dir)
        except OSError:
            pass
        print("[tmp] cleaned")


if __name__ == "__main__":
    main()
