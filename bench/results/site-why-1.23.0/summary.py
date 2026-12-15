#!/usr/bin/env python3
"""Medians of a site-why session (site_why.sh, and control.sh when present), stdlib only.

    summary.py <site-why/LABEL dir>   ->  Markdown on stdout

Counted reps are rep >= 1 (rep 0 is the warm-up, and the PXD000001 accuracy run). Wall time is /usr/bin/time -v's
(2 decimals, as in every site-why record); MB = maxrss kB / 1024. DirecTag: this session's runs when there are any,
else the site-why-1.21.3 medians (dax, 2026-12-07: PXD047793 626.56 s, 71,646,844 kB; PXD028735 388.60 s, read 0
spectra). Runs marked disturbed are listed, not dropped (the frozen protocol keeps every counted rep).
"""
import csv
import statistics as st
import sys
from pathlib import Path

W = Path(sys.argv[1])
DT_1213 = {'PXD047793': (626.56, 71646844), 'PXD028735': (388.60, None)}
OLD = {'PXD047793': '1.21.3: 6.82 s, 479 MB (2026-12-07); 1.15.0: 5.07 s (control)',
       'PXD028735': '1.21.3: 10.76 s, 1,457 MB (2026-12-07); 1.15.0: 4.68 s (control)'}


def rows(f):
    with open(f) as h:
        return list(csv.DictReader(h, delimiter='\t'))


def mb(kb):
    return kb / 1024


def fmt_runs(rs):
    return ' / '.join(r['wall_s'] for r in rs)


raw = rows(W / 'raw.tsv')
label = raw[0]['label'] if raw else '?'
print(f'# site-why, FASTag {label}\n')
st_file = W / 'STATUS'
if st_file.exists():
    lines = st_file.read_text().splitlines()
    print(f'- {lines[0]}\n- {lines[-1]}')
bad = [r for r in raw if r['rc'] != '0' and r['tool'] == 'fastag']
dist = [r for r in raw if r['status'] != 'ok']
print(f'- runs: {len(raw)}; FASTag runs with exit != 0: {len(bad)}; disturbed (recorded, kept): {len(dist)}')
for r in dist:
    print(f"  - {r['tool']} {r['dataset']} rep {r['rep']}: pre_busy {r['pre_busy']}, foreign {r['foreign_cores']}")
print()
print('| tool | data | reps (wall s) | median wall s | median MB | tags |')
print('|---|---|---|---|---|---|')
med = {}
for tool in ('fastag', 'directag'):
    for ds in ('PXD047793', 'PXD028735'):
        rs = [r for r in raw if r['tool'] == tool and r['dataset'] == ds and int(r['rep']) >= 1]
        if not rs:
            continue
        w = st.median(float(r['wall_s']) for r in rs)
        m = st.median(mb(int(r['maxrss_kb'])) for r in rs)
        med[tool, ds] = (w, m)
        tags = sorted({r['tags_check'] if tool == 'fastag' else f"{r['out_lines']} lines" for r in rs})
        print(f"| {tool} | {ds} | {fmt_runs(rs)} | {w:.2f} | {m:,.0f} | {', '.join(tags)} |")
acc = [r for r in raw if r['dataset'] == 'PXD000001']
for r in acc:
    print(f"\nPXD000001 (matched, accuracy only): {r['out_lines']} lines, sha256 {r['out_sha256'][:8]}..., {r['tags_check']}")
warm = [r for r in raw if r['tool'] == 'fastag' and r['rep'] == '0' and r['dataset'] != 'PXD000001']
print('\nWarm-ups: ' + ', '.join(f"{r['dataset']} {r['wall_s']} s" for r in warm))

print('\n| data | FASTag | DirecTag | ratio (wall, memory) |')
print('|---|---|---|---|')
for ds in ('PXD047793', 'PXD028735'):
    if ('fastag', ds) not in med:
        continue
    fw, fm = med['fastag', ds]
    if ('directag', ds) in med:
        dw, dm = med['directag', ds]
        src = 'this session'
    else:
        dw, dkb = DT_1213[ds]
        dm = mb(dkb) if dkb else None
        src = 'site-why-1.21.3, 2026-12-07'
    if ds == 'PXD028735':
        ratio = 'DirecTag reads 0 spectra'
    else:
        ratio = f'{dw / fw:.0f}x faster, {dm / fm:.0f}x less memory'
    dms = f', {dm:,.0f} MB' if dm else ''
    print(f'| {ds} | {fw:.2f} s, {fm:,.0f} MB | {dw:.2f} s{dms} ({src}) | {ratio} |')
print('\nEarlier: ' + '; '.join(f'{k} {v}' for k, v in OLD.items()))

c = W / 'control' / 'raw.tsv'
if c.exists():
    cr = rows(c)
    print('\n## Control (interleaved, reps 1-5)\n')
    print('| variant | data | median wall s | min-max | median MB | tags | disturbed |')
    print('|---|---|---|---|---|---|---|')
    for v in dict.fromkeys(r['variant'] for r in cr):
        for ds in ('PXD047793', 'PXD028735'):
            rs = [r for r in cr if r['variant'] == v and r['dataset'] == ds and int(r['rep']) >= 1]
            if not rs:
                continue
            ws = [float(r['wall_s']) for r in rs]
            m = st.median(mb(int(r['maxrss_kb'])) for r in rs)
            tags = ', '.join(sorted({r['tags_check'] for r in rs}))
            nd = sum(r['status'] != 'ok' for r in rs)
            print(f'| {v} | {ds} | {st.median(ws):.2f} | {min(ws):.2f}-{max(ws):.2f} | {m:,.0f} | {tags} | {nd} |')
