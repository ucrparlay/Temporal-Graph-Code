#!/usr/bin/env python3
"""Compute PC normalized runtime from experiments/overall/log/ours_pc/{timestamp,interval,interval_cpam}."""
from pathlib import Path
import argparse
import math
import re

DATASETS = ["growth", "youtube", "stackoverflow", "reddit", "btc-stream", "bitcoin", "wikipedia", "reference"]
DISPLAY = {"growth": "Flickr", "youtube": "YouTube", "stackoverflow": "StackOverflow", "reddit": "Reddit-Reply", "btc-stream": "BTC-Stream", "bitcoin": "Bitcoin", "wikipedia": "Wikipedia", "reference": "Reference"}
METRICS = ("query_median_sum_s", "total_with_extract_s")


def parse_summary(line):
    if not line.startswith("[query_summary]"):
        return None
    return dict(re.findall(r'([A-Za-z_]+)=([^\s]+)', line))


def load_entries(folder):
    entries = {}
    if not folder.is_dir():
        return entries
    for file in sorted(folder.rglob('*')):
        if not file.is_file() or file.suffix.lower() not in ('.txt', '.log'):
            continue
        try:
            with file.open('r', encoding='utf-8', errors='replace') as f:
                summaries = [s for line in f if (s := parse_summary(line)) is not None]
        except OSError:
            continue
        for s in summaries:
            graph = s.get('graph_name', '').lower()
            mode = s.get('mode', '').lower()
            if graph not in DISPLAY or mode not in ('temporal', 'static'):
                continue
            key = (graph, mode)
            if key in entries:
                raise ValueError(f'Duplicate results in {folder}: {key} ({entries[key][0]} and {file})')
            entries[key] = (file, s)
    return entries


def number(entry, field):
    try:
        v = float(entry[field])
        return v if math.isfinite(v) else None
    except (KeyError, ValueError, TypeError):
        return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parent / '../overall/log/ours_pc', help='Directory containing timestamp/, interval/, interval_cpam/')
    args = parser.parse_args()
    root = args.root.resolve()
    print(f'Log root: {root}')
    print('Dataset         Timestamp (CSR)  Interval (IT)  Interval (CPAM)')
    print('-' * 65)
    ratios = {}
    for variant in ('timestamp', 'interval', 'interval_cpam'):
        entries = load_entries(root / variant)
        ratios[variant] = {}
        for name in DATASETS:
            static_entry = entries.get((name, 'static'))
            temporal_entry = entries.get((name, 'temporal'))
            if not static_entry:
                continue
            _, stat = static_entry
            denominator = number(stat, 'query_median_sum_s')
            if variant == 'interval_cpam':
                numerator = number(stat, 'total_with_extract_s')
            else:
                numerator = number(temporal_entry[1], 'query_median_sum_s') if temporal_entry else None
            if numerator is not None and denominator is not None and denominator > 0:
                ratios[variant][name] = numerator / denominator
    for name in DATASETS:
        fields = [f'{ratios[v][name]:.6f}' if name in ratios[v] else 'N/A' for v in ('timestamp', 'interval', 'interval_cpam')]
        print(f'{DISPLAY[name]:<16}{fields[0]:>15}{fields[1]:>15}{fields[2]:>17}')
    print('\nPython arrays in dataset order:')
    for variant in ('timestamp', 'interval', 'interval_cpam'):
        vals = [f'{ratios[variant][name]:.6f}' if name in ratios[variant] else 'np.nan' for name in DATASETS]
        print(f'{variant}: [{", ".join(vals)}]')
    print('\nMissing logs or incomplete query_summary entries appear as N/A / np.nan.')

if __name__ == '__main__':
    main()
