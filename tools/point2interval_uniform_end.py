#!/usr/bin/env python3
import argparse
import gzip
import random
import sys
from typing import Optional

def open_maybe_gz(path: str, mode: str = "rt"):
    if path.endswith(".gz"):
        return gzip.open(path, mode)
    return open(path, mode)

def parse_args():
    ap = argparse.ArgumentParser(
        description=(
            "Convert point-timestamp temporal edges (u v t) into interval edges (u v st ed). "
            "For each edge: st=t (after optional normalization), "
            "ed is sampled uniformly from [st, min(Tmax, st + floor(a*(Tmax-Tmin)))] "
            "where Tmin/min(st) and Tmax/max(st) are computed from the input."
        )
    )
    ap.add_argument("--in", dest="inp", required=True,
                    help="input .txt or .txt.gz, lines like: u v t (SNAP-style). Comments start with #")
    ap.add_argument("--out", required=True,
                    help="output .tsv, lines: u\\tv\\tst\\ted")
    ap.add_argument("--u_col", type=int, default=0,
                    help="0-based index of u column (default=0)")
    ap.add_argument("--v_col", type=int, default=1,
                    help="0-based index of v column (default=1)")
    ap.add_argument("--time_col", type=int, default=2,
                    help="0-based index of time column (default=2 for u v t)")
    ap.add_argument("--delimiter", default=None,
                    help="delimiter for splitting columns. default: any whitespace. use ',' for CSV-like")
    ap.add_argument("--seed", type=int, default=1,
                    help="random seed (default=1)")
    ap.add_argument("--skip_self_loops", action="store_true",
                    help="drop edges with u==v")
    ap.add_argument("--bidirectional", action="store_true",
                    help="also output reversed edges v u st ed (CAUTION: don't double-do if benchmark already makes bidir)")
    ap.add_argument("--header", action="store_true",
                    help="write header line: u v st ed")
    ap.add_argument("--limit", type=int, default=-1,
                    help="read at most this many DATA edges (-1 = all)")
    # optional time normalization knobs
    ap.add_argument("--shift_to_zero", action="store_true",
                    help="set st := st - min_t before sampling ed (so time starts at 0).")
    ap.add_argument("--time_div", type=int, default=1,
                    help="after optional shift_to_zero, do st := st // time_div (e.g., 86400 for day-bucket). default=1")
    # NEW: length cap ratio
    ap.add_argument("--a", type=float, default=1.0,
                    help="cap interval length by a*(Tmax-Tmin), where Tmin/min(st), Tmax/max(st) after normalization. "
                         "ed ~ Uniform[st, min(Tmax, st+floor(a*(Tmax-Tmin)))] . a in [0,1]. default=1.0")
    return ap.parse_args()

def split_line(line: str, delimiter: Optional[str]):
    if delimiter is not None:
        return line.split(delimiter)
    return line.split()

def try_parse_int(s: str):
    return int(s)

def first_pass_get_minmax_t(args):
    min_t = None
    max_t = None
    n_data = 0

    with open_maybe_gz(args.inp, "rt") as f:
        for line in f:
            if args.limit >= 0 and n_data >= args.limit:
                break
            line = line.strip()
            if not line or line.startswith("#"):
                continue

            if "," in line and (args.delimiter is None or args.delimiter == ","):
                line = line.replace(",", " ")

            parts = split_line(line, args.delimiter)

            try:
                t = try_parse_int(parts[args.time_col])
            except Exception:
                continue

            if min_t is None or t < min_t:
                min_t = t
            if max_t is None or t > max_t:
                max_t = t
            n_data += 1

    if max_t is None or min_t is None:
        raise RuntimeError("no valid data edges found (check columns / delimiter)")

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

    # Pass 1: find raw min/max time (for shift_to_zero)
    min_t_raw, max_t_raw, n_data = first_pass_get_minmax_t(args)

    def norm_time(t: int) -> int:
        if args.shift_to_zero:
            t = t - min_t_raw
        t = t // args.time_div
        return t

    # After normalization, global Tmin/Tmax for st
    Tmin = norm_time(min_t_raw)
    Tmax = norm_time(max_t_raw)

    if Tmax < Tmin:
        print(f"ERROR: normalized Tmax({Tmax}) < Tmin({Tmin}) (check shift/div)", file=sys.stderr)
        return 1

    span = Tmax - Tmin
    # length cap in time units (integer)
    L_cap = int(args.a * span)  # floor

    # Pass 2: write intervals
    written = 0
    dropped = 0

    with open_maybe_gz(args.inp, "rt") as fin, open(args.out, "wt") as fout:
        if args.header:
            fout.write("u\tv\tst\ted\n")

        for line in fin:
            if args.limit >= 0 and (written + dropped) >= args.limit:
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
                t_raw = try_parse_int(parts[args.time_col])
            except Exception:
                continue

            if args.skip_self_loops and u == v:
                dropped += 1
                continue

            st = norm_time(t_raw)
            if st < Tmin or st > Tmax:
                dropped += 1
                continue

            # NEW sampling window:
            # ed in [st, min(Tmax, st + L_cap)]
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

    print(
        f"[point2interval_uniform_end] in={args.inp} out={args.out} "
        f"data_edges≈{n_data} written={written} dropped={dropped} "
        f"t_raw_range=[{min_t_raw},{max_t_raw}] "
        f"shift_to_zero={args.shift_to_zero} time_div={args.time_div} "
        f"Tmin={Tmin} Tmax={Tmax} span={span} a={args.a} L_cap={L_cap} "
        f"seed={args.seed} bidir={args.bidirectional}",
        file=sys.stderr
    )
    return 0

if __name__ == "__main__":
    raise SystemExit(main())


#python point2interval_uniform_end.py \
 # --in ../dataset/sx-stackoverflow.txt.gz \
  #--out ../dataset/sx-stackoverflow2.iv.tsv \
  #--a 0.5 \
  #--seed 1