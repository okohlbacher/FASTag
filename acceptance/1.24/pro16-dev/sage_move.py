#!/usr/bin/env python3
"""Where the P+16 PSMs of a closed Sage search (+15.995 on M, W, P) go in a wider one (also Y, F, H).
usage: sage_move.py closed.tsv wide.tsv [tags_check.psms.tsv]"""
import csv, sys
from collections import Counter
sys.path.insert(0, __import__("os").path.dirname(__file__))
from site_classes import parse, fold
csv.field_size_limit(1 << 30)
def load(f):
    d = {}
    for r in csv.DictReader(open(f), delimiter="\t"):
        if r["label"] == "1" and float(r["spectrum_q"]) <= 0.01:
            d[(r["filename"], r["scannr"])] = r
    return d
c, w = load(sys.argv[1]), load(sys.argv[2])
def ox_sites(p):
    seq, mods = parse(p)
    return seq, [(i, res, m) for i, res, m in mods if abs(m - 15.9949) < 0.01]
tot = Counter(); single = Counter()
for key, r in c.items():
    seq, ox = ox_sites(r["peptide"])
    if not any(res == "P" for _, res, _ in ox):
        continue
    _, mods = parse(r["peptide"])
    one = len(mods) == 1
    x = w.get(key)
    if x is None:
        out = "not at 1% FDR in the wide search"
    else:
        seq2, ox2 = ox_sites(x["peptide"])
        if fold(seq2) != fold(seq):
            out = "other peptide"
        else:
            res2 = "".join(sorted(res for _, res, _ in ox2))
            if any(res == "P" for _, res, _ in ox2):
                out = "still P+16" + ("" if res2 == "P" else f" (oxidized: {res2})")
            else:
                out = f"+16 moved to {res2 or 'none'}"
    tot[out] += 1
    if one: single[out] += 1
n = sum(tot.values()); n1 = sum(single.values())
print(f"closed P+16 PSMs: {n} (single-modification {n1}); closed PSMs {len(c)}, wide PSMs {len(w)}")
for k, v in tot.most_common(): print(f"  {v}\t{k}\t(single: {single[k]})")
# wide search's own +15.995 site distribution
sites = Counter()
for r in w.values():
    for _, res, _ in ox_sites(r["peptide"])[1]: sites[res] += 1
print("wide search +15.995 sites:", sites.most_common())
sites = Counter()
for r in c.values():
    for _, res, _ in ox_sites(r["peptide"])[1]: sites[res] += 1
print("closed search +15.995 sites:", sites.most_common())
