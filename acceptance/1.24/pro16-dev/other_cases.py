#!/usr/bin/env python3
"""Single P+16 Sage PSMs that FASTag sampled on another peptide or shift: what FASTag placed instead.
usage: other_cases.py psms.tsv delta_spectra.tsv"""
import csv, sys
from collections import Counter
sys.path.insert(0, __import__("os").path.dirname(__file__))
from site_classes import parse, fold
csv.field_size_limit(1 << 30)
ds = {r["spectrum"]: r for r in csv.DictReader(open(sys.argv[2]), delimiter="\t")}
c = Counter(); ex = Counter()
for x in csv.DictReader(open(sys.argv[1]), delimiter="\t"):
    if x["class"] != "P+15.995" or x.get("outcome") != "other peptide or shift":
        continue
    s = ds[x["scan"]]
    seq, _ = parse(x["peptide"])
    same = fold(s["peptide"]) == fold(seq)
    sub = fold(s["peptide"]) in fold(seq) or fold(seq) in fold(s["peptide"])
    d = float(s["delta_full"] or 0)
    kind = ("same peptide" if same else "nested peptide" if sub else "other peptide") + ", gap " + (
        "0 (exact)" if abs(d) < 1e-6 else f"{d:+.2f}" if abs(d) < 400 else "large")
    c[kind] += 1
    ex[(seq, s["peptide"], round(d, 3), s["interp"])] += 1
for k, v in c.most_common(12): print(v, k)
print("examples:")
for k, v in ex.most_common(8): print(v, k)
