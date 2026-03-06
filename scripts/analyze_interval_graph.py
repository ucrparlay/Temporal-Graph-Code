#!/usr/bin/env python3
# -*- coding: utf-8 -*-

import argparse
import gzip
import os
import time
from dataclasses import dataclass
from typing import Optional, Tuple

import numpy as np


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


# ---------------- TSV helpers ----------------

def open_maybe_gz(path: str, mode: str = "rt"):
    if path.endswith(".gz"):
        return gzip.open(path, mode)
    return open(path, mode)


def parse_4cols(line: str, delimiter: Optional[str]) -> Optional[Tuple[int, int, int, int]]:
    """
    Parse a line into (u,v,st,ed).
    - skip empty / comment lines
    - allow header lines: if first token not int -> return None
    - allow comma separated: "1,2,3,4" treated as whitespace-separated
    """
    line = line.strip()
    if not line or line.startswith("#"):
        return None

    if "," in line and (delimiter is None or delimiter == ","):
        line = line.replace(",", " ")

    parts = line.split(delimiter) if delimiter is not None else line.split()
    if len(parts) < 4:
        return None
    try:
        u = int(parts[0])
        v = int(parts[1])
        st = int(parts[2])
        ed = int(parts[3])
    except Exception:
        return None
    return u, v, st, ed


# ---------------- pass1: bucketize TSV into binary buckets ----------------
# record layout: u,v,st,ed (uint32) => 16 bytes
REC_DTYPE_TSV = np.dtype(
    {
        "names": ("u", "v", "st", "ed"),
        "formats": ("<u4", "<u4", "<u4", "<u4"),
        "offsets": (0, 4, 8, 12),
        "itemsize": 16,
    }
)


def pass1_bucketize_tsv(
    tsv_path: str,
    tmp_dir: str,
    K: int,
    delimiter: Optional[str],
    chunk_lines: int = 2_000_000,
    report_every_lines: int = 10_000_000,
    undirected_canonical: bool = True,
    skip_self_loops: bool = True,
):
    """
    Stream TSV, hash by (min(u,v), max(u,v)) if undirected_canonical,
    write binary records into K buckets.
    Track:
      - min_ts = min(st)
      - max_ts = max(ed)
      - max_vid = max(max(u), max(v))
      - total_intervals = number of intervals (lines kept)
    """
    ensure_dir(tmp_dir)
    bucket_paths = [os.path.join(tmp_dir, f"bucket_{i:04d}.bin") for i in range(K)]
    fps = [open(p, "wb", buffering=16 * 1024 * 1024) for p in bucket_paths]

    min_ts = None
    max_ts = None
    max_vid = 0
    total = 0
    dropped = 0

    pow2 = (K & (K - 1)) == 0
    mask = K - 1

    t0 = time.time()

    def bucket_id(a: np.ndarray, b: np.ndarray) -> np.ndarray:
        key = (a.astype(np.uint64) * 1315423911 + b.astype(np.uint64) * 2654435761) & 0xFFFFFFFFFFFFFFFF
        if pow2:
            return (key & mask).astype(np.int32, copy=False)
        return (key % K).astype(np.int32, copy=False)

    with open_maybe_gz(tsv_path, "rt") as f:
        buf_u = []
        buf_v = []
        buf_st = []
        buf_ed = []
        lines_seen = 0

        def flush_chunk():
            nonlocal min_ts, max_ts, max_vid, total, dropped
            if not buf_u:
                return
            u = np.array(buf_u, dtype=np.uint32)
            v = np.array(buf_v, dtype=np.uint32)
            st = np.array(buf_st, dtype=np.uint32)
            ed = np.array(buf_ed, dtype=np.uint32)

            # stats
            if st.size:
                cmin = int(st.min())
                cmax = int(ed.max())
                min_ts = cmin if min_ts is None else min(min_ts, cmin)
                max_ts = cmax if max_ts is None else max(max_ts, cmax)
            max_vid = int(max(max_vid, int(u.max(initial=0)), int(v.max(initial=0))))
            total += int(u.size)

            # canonicalize undirected
            if undirected_canonical:
                a = np.minimum(u, v)
                b = np.maximum(u, v)
            else:
                a = u
                b = v

            bid = bucket_id(a, b)
            order = np.argsort(bid, kind="stable")
            bid_s = bid[order]

            rec = np.empty(order.size, dtype=REC_DTYPE_TSV)
            rec["u"] = a[order]
            rec["v"] = b[order]
            rec["st"] = st[order]
            rec["ed"] = ed[order]

            if bid_s.size:
                cuts = np.flatnonzero(bid_s[1:] != bid_s[:-1]) + 1
                starts = np.concatenate(([0], cuts))
                ends = np.concatenate((cuts, [bid_s.size]))
                for s, e in zip(starts, ends):
                    bkt = int(bid_s[s])
                    fps[bkt].write(rec[s:e].tobytes())

            buf_u.clear()
            buf_v.clear()
            buf_st.clear()
            buf_ed.clear()

        for line in f:
            lines_seen += 1
            parsed = parse_4cols(line, delimiter)
            if parsed is None:
                continue
            u, v, st, ed = parsed

            # sanity
            if st < 0 or ed < 0 or st > ed:
                dropped += 1
                continue
            if skip_self_loops and u == v:
                dropped += 1
                continue

            buf_u.append(u)
            buf_v.append(v)
            buf_st.append(st)
            buf_ed.append(ed)

            if len(buf_u) >= chunk_lines:
                flush_chunk()

            if report_every_lines and lines_seen % report_every_lines == 0:
                dt = time.time() - t0
                rate = total / max(dt, 1e-9)
                print(f"[pass1] lines_seen={lines_seen} intervals={total} "
                      f"({rate/1e6:.2f} Mintervals/s) ts=[{min_ts},{max_ts}] dropped={dropped}")

        flush_chunk()

    for fp in fps:
        fp.flush()
        fp.close()

    if min_ts is None or max_ts is None:
        raise RuntimeError("no valid intervals parsed from TSV")

    print(f"[pass1 done] intervals={total} dropped={dropped} "
          f"ts_min={min_ts} ts_max={max_ts} max_vid={max_vid}")
    return bucket_paths, int(min_ts), int(max_ts), int(max_vid), int(total), int(dropped)


# ---------------- pass2: per-bucket sort & aggregate ----------------

def process_bucket_tsv(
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

    data = np.fromfile(path, dtype=REC_DTYPE_TSV)
    if data.size == 0:
        return

    # sort by (u,v,st,ed)
    order = np.lexsort((data["ed"], data["st"], data["v"], data["u"]))
    data = data[order]

    u_arr = data["u"].astype(np.uint32, copy=False)
    v_arr = data["v"].astype(np.uint32, copy=False)
    st_arr = data["st"].astype(np.int64, copy=False)
    ed_arr = data["ed"].astype(np.int64, copy=False)

    m = data.size
    if m == 0:
        return

    # group boundaries by (u,v) for degree counting once per unique edge
    duv = (u_arr[1:] != u_arr[:-1]) | (v_arr[1:] != v_arr[:-1])
    cuts = np.flatnonzero(duv) + 1
    starts = np.concatenate(([0], cuts))

    uu = u_arr[starts]
    vv = v_arr[starts]
    mask_ok = (uu < n_vertices) & (vv < n_vertices) & (uu != vv)
    uu_ok = uu[mask_ok]
    vv_ok = vv[mask_ok]
    if uu_ok.size:
        np.add.at(deg, uu_ok, 1)
        np.add.at(deg, vv_ok, 1)

    # coverage + interval length stats: per interval row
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

    for st, ed in zip(st_arr, ed_arr):
        if ed < st:
            continue
        # clamp to global window
        if ed < T0 or st > T1:
            continue
        if st < T0:
            st = T0
        if ed > T1:
            ed = T1

        L = int(ed - st + 1)
        add_interval(L)

        b0 = t2bin(int(st))
        b1 = t2bin(int(ed))
        cov[b0] += 1
        if b1 + 1 < cover_size:
            cov[b1 + 1] -= 1
        if rs_append is not None:
            rs_append(L / span)


def pass2_analyze_tsv(
    bucket_paths,
    n_vertices: int,
    ts_min: int,
    ts_max: int,
    time_bins: int,
    sample_edges: int = 0,
    report_every_buckets: int = 8,
):
    deg = np.zeros(n_vertices, dtype=np.uint32)

    interval_stats = IntervalStats()
    ratio_samples = []
    cover_diff = np.zeros(time_bins + 1, dtype=np.int64)

    t0 = time.time()
    for bi, p in enumerate(bucket_paths):
        process_bucket_tsv(
            p,
            n_vertices,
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
        print("[intervals] none parsed (check TSV format)")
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
    ap.add_argument("tsv", help="path to interval TSV: u v st ed (supports .gz)")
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

    ap.add_argument("--delimiter", default=None,
                    help="delimiter for TSV. default: whitespace. use ',' for CSV-like")
    ap.add_argument("--directed", action="store_true",
                    help="treat edges as directed (degree will be out-degree only; no canonicalization)")
    ap.add_argument("--skip_self_loops", action="store_true", help="drop u==v lines")

    ap.add_argument("--n_override", type=int, default=0,
                    help="if >0, override number of vertices (else inferred from max vertex id + 1)")
    ap.add_argument("--tmin_override", type=int, default=-1,
                    help="if >=0, override ts_min used for coverage mapping")
    ap.add_argument("--tmax_override", type=int, default=-1,
                    help="if >=0, override ts_max used for coverage mapping")

    # perf knobs
    ap.add_argument("--chunk_lines", type=int, default=2_000_000, help="pass1 chunk lines")
    ap.add_argument("--report_every_lines", type=int, default=10_000_000, help="pass1 report interval (lines)")
    ap.add_argument("--report_every_buckets", type=int, default=8, help="pass2 report interval (buckets)")

    args = ap.parse_args()

    if args.K <= 0:
        raise SystemExit("--K must be > 0")
    if args.time_bins <= 10:
        raise SystemExit("--time_bins too small")

    ensure_dir(args.tmp_dir)

    print(f"[input] {args.tsv}")
    print(f"[tmp] {args.tmp_dir}  K={args.K}  time_bins={args.time_bins}")

    undirected_canonical = (not args.directed)
    skip_self = args.skip_self_loops

    t0 = time.time()
    bucket_paths, ts_min, ts_max, max_vid, total_intervals, dropped = pass1_bucketize_tsv(
        args.tsv,
        args.tmp_dir,
        args.K,
        delimiter=args.delimiter,
        chunk_lines=args.chunk_lines,
        report_every_lines=args.report_every_lines,
        undirected_canonical=undirected_canonical,
        skip_self_loops=skip_self,
    )
    t1 = time.time()
    rate = total_intervals / max(t1 - t0, 1e-9)
    print(f"[time] pass1={t1-t0:.2f}s  (~{rate/1e6:.2f} Mintervals/s)")

    if args.tmin_override >= 0:
        ts_min = int(args.tmin_override)
    if args.tmax_override >= 0:
        ts_max = int(args.tmax_override)
    if ts_max < ts_min:
        raise SystemExit(f"bad time window: ts_min={ts_min} ts_max={ts_max}")

    n_vertices = int(args.n_override) if args.n_override > 0 else (max_vid + 1)
    if n_vertices <= 0:
        n_vertices = 1

    deg, istat, ratio_samples, cover, cover_pct = pass2_analyze_tsv(
        bucket_paths,
        n_vertices,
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

#python3 analyze_interval_graph.py ../dataset/sx-stackoverflow2.iv.tsv --out_prefix stackoverflow_iv