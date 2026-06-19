#!/usr/bin/env python3
"""Pivot a long-form benchmark_results CSV into a tidy ktfc-vs-kcore_k table.

One row per (graph, window) that has a ktfc result:
  times for kcore_k temporal/static, extract_s, ktfc, slowdown ratios,
  and the core-size cross-check between the two implementations.

Usage: python3 csv_ktfc_compare.py [benchmark_results_<tag>.csv]
       (defaults to the newest benchmark_results_*.csv in this script's
        results/ directory)
Writes: <input_basename>_ktfc_compare.csv next to the input.
"""
import csv
import glob
import os
import sys


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    if len(sys.argv) > 1:
        src = sys.argv[1]
    else:
        cands = sorted(glob.glob(os.path.join(here, "results", "benchmark_results_*.csv")),
                       key=os.path.getmtime)
        cands = [c for c in cands if "_summary" not in c and "_breakdown" not in c
                 and "_ktfc_compare" not in c]
        if not cands:
            sys.exit("no benchmark_results_*.csv found")
        src = cands[-1]

    rows = list(csv.DictReader(open(src)))
    data = {}
    for r in rows:
        key = (r["graph"], r["window_pct"])
        d = data.setdefault(key, {"ts": (r["ts_start"], r["ts_end"])})
        d[f"{r['algorithm']}/{r['mode']}"] = r

    def fnum(row, field):
        try:
            return float(row[field])
        except (KeyError, TypeError, ValueError):
            return None

    out_path = src.replace(".csv", "_ktfc_compare.csv")
    with open(out_path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["graph", "window", "ts_start", "ts_end",
                    "kcore_k_temporal_s", "kcore_k_static_s", "extract_s", "ktfc_s",
                    "ktfc_slowdown_vs_static", "ktfc_slowdown_vs_temporal",
                    "core_size_kcore_k", "core_size_ktfc", "sizes_match"])
        n = 0
        for (g, wl), d in sorted(data.items()):
            kf = d.get("ktfc/baseline")
            if kf is None:
                continue
            kt, ks = d.get("kcore_k/temporal"), d.get("kcore_k/static")
            t_kt = fnum(kt, "avg_time_s") if kt else None
            t_ks = fnum(ks, "avg_time_s") if ks else None
            t_kf = fnum(kf, "avg_time_s")
            ext = fnum(ks, "extract_s") if ks else None
            sz_k = (ks or kt or {}).get("extra_info", "")
            sz_f = kf.get("extra_info", "")
            w.writerow([
                g, wl, d["ts"][0], d["ts"][1],
                f"{t_kt:.3f}" if t_kt is not None else "",
                f"{t_ks:.3f}" if t_ks is not None else "",
                f"{ext:.3f}" if ext is not None else "",
                f"{t_kf:.3f}" if t_kf is not None else "FAILED",
                f"{t_kf / t_ks:.2f}x" if (t_kf and t_ks) else "",
                f"{t_kf / t_kt:.2f}x" if (t_kf and t_kt) else "",
                sz_k, sz_f,
                "YES" if (sz_k and sz_k == sz_f) else ("NO" if sz_k and sz_f else "?"),
            ])
            n += 1
    # Stable-path copy so tools/scripts can always find the newest table
    # without knowing the run tag.
    latest = os.path.join(os.path.dirname(out_path), "ktfc_compare_latest.csv")
    with open(out_path) as fin, open(latest, "w") as fout:
        fout.write(fin.read())
    print(f"wrote {out_path} ({n} comparison rows)")
    print(f"wrote {latest}")


if __name__ == "__main__":
    main()
