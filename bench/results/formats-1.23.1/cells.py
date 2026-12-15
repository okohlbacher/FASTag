#!/usr/bin/env python3
"""Medians per cell and arm of a runs.tsv written by mzpeak_speed.sh or formats.sh (stdlib only).

    cells.py RUNS.tsv --keys input,threads --arm arm [--drop pos=w] [--order "old rel new"]
             [--ratio new:rel ...] [--md5 md5 ...]          ->  Markdown on stdout

A run is one row per attempt; per run (its rundir without the .a<k> suffix) the first attempt with status ok is used,
else the last attempt (counted as "kept disturbed"). Rows matching a --drop column=value (warm-ups) are left out.
Per cell (the --keys columns) and arm: runs used, median / min / max wall (wall_ns: date around /usr/bin/time),
median CPU (user + sys), median sys, median peak RSS (MiB = kB / 1024), runs with exit code != 0. Then, per cell, the
ratios of median walls a/b for each --ratio a:b, and the distinct digests per arm for each --md5 column (8 characters
and a count). The record mzpeak-speed-2026-12-09 reported the minimum wall; both are given here.
"""
import argparse
import csv
import re
import statistics as st
from collections import defaultdict

ap = argparse.ArgumentParser()
ap.add_argument('runs')
ap.add_argument('--keys', required=True)
ap.add_argument('--arm', required=True)
ap.add_argument('--drop', action='append', default=[])
ap.add_argument('--order', default='')
ap.add_argument('--ratio', action='append', default=[])
ap.add_argument('--md5', action='append', default=[])
a = ap.parse_args()
keys = a.keys.split(',')
drops = [d.split('=', 1) for d in a.drop]

with open(a.runs) as h:
    rows = list(csv.DictReader(h, delimiter='\t'))
rows = [r for r in rows if not any(r.get(c) == v for c, v in drops)]

chosen, kept_disturbed = {}, 0
for r in rows:  # file order is attempt order
    rid = re.sub(r'\.a\d+$', '', r['rundir'])
    prev = chosen.get(rid)
    if prev is None or prev['status'] != 'ok':
        chosen[rid] = r
runs = list(chosen.values())
kept_disturbed = sum(r['status'] != 'ok' for r in runs)

cells = defaultdict(lambda: defaultdict(list))
for r in runs:
    cells[tuple(r[k] for k in keys)][r[a.arm]].append(r)
arms = a.order.split() or sorted({r[a.arm] for r in runs})


def f(r, c):
    return float(r[c])


print(f'# {a.runs}\n')
print(f'- runs used: {len(runs)} (warm-ups dropped: {", ".join(a.drop) or "none"}); kept disturbed: {kept_disturbed}; '
      f'attempts in the file: {len(rows)}; exit code != 0: {sum(r["rc"] != "0" for r in runs)}\n')
print(f'| {" | ".join(keys)} | {a.arm} | n | median wall s | min | max | median CPU s | median sys s | median RSS MiB | rc!=0 |')
print('|' + '---|' * (len(keys) + 9))
for ck, byarm in cells.items():
    for arm in arms:
        rs = byarm.get(arm)
        if not rs:
            continue
        ok = [r for r in rs if r['rc'] == '0'] or rs
        w = [f(r, 'wall_ns') for r in ok]
        print(f'| {" | ".join(ck)} | {arm} | {len(ok)} | {st.median(w):.3f} | {min(w):.3f} | {max(w):.3f} | '
              f'{st.median(f(r, "user_s") + f(r, "sys_s") for r in ok):.2f} | {st.median(f(r, "sys_s") for r in ok):.2f} | '
              f'{st.median(int(r["maxrss_kb"]) for r in ok) / 1024:,.0f} | {len(rs) - len([r for r in rs if r["rc"] == "0"])} |')

if a.ratio:
    print(f'\n## Ratios of median wall (min-wall ratio in brackets)\n')
    print(f'| {" | ".join(keys)} | ' + ' | '.join(a.ratio) + ' |')
    print('|' + '---|' * (len(keys) + len(a.ratio)))
    for ck, byarm in cells.items():
        out = []
        for rt in a.ratio:
            x, y = rt.split(':')
            if byarm.get(x) and byarm.get(y):
                wx = [f(r, 'wall_ns') for r in byarm[x] if r['rc'] == '0']
                wy = [f(r, 'wall_ns') for r in byarm[y] if r['rc'] == '0']
                out.append(f'{st.median(wx) / st.median(wy):.2f} ({min(wx) / min(wy):.2f})' if wx and wy else 'n/a')
            else:
                out.append('')
        print(f'| {" | ".join(ck)} | ' + ' | '.join(out) + ' |')

for col in a.md5:
    print(f'\n## Distinct {col} per cell and {a.arm}\n')
    print(f'| {" | ".join(keys)} | ' + ' | '.join(arms) + ' |')
    print('|' + '---|' * (len(keys) + len(arms)))
    for ck, byarm in cells.items():
        out = []
        for arm in arms:
            c = defaultdict(int)
            for r in byarm.get(arm, []):
                c[r[col][:8]] += 1
            out.append(', '.join(f'{k} x{v}' for k, v in sorted(c.items())))
        print(f'| {" | ".join(ck)} | ' + ' | '.join(out) + ' |')
