#!/usr/bin/env python3
"""For matched in-region single-modification samples: the ions that separate Sage's site k from each neighbour
inside the region (k+1: b_(k+1), y_(L-k-1); k-1: b_k, y_(L-k)), counted as for Sage's site / against / none seen."""
import csv, sys
from collections import Counter, defaultdict
csv.field_size_limit(1 << 30)
tab = defaultdict(Counter)
for a in sys.argv[1:]:
    p, r = a.split(":") if ":" in a else (a + "/closed.psms.tsv", a + "/rescore_strict.tsv")
    rs = {x["spectrum"]: x for x in csv.DictReader(open(r), delimiter="\t")}
    for x in csv.DictReader(open(p), delimiter="\t"):
        o = x.get("outcome", "")
        if not o or o in ("not sampled", "other peptide or shift", "site outside region"):
            continue
        s = rs.get(x["scan"])
        if not s:
            continue
        k = int(x["site"]) - 1
        L = len(s["peptide"])
        lo, hi = (int(v) - 1 for v in s["region"].split("-"))
        ion = lambda st, i: st[i - 1] == "1" if 1 <= i <= L - 1 else False
        b0, b1, y0, y1 = s["b0"], s["b1"], s["y0"], s["y1"]
        for side, nb in (("next", k + 1), ("previous", k - 1)):
            if not (lo <= nb <= hi):
                continue
            if side == "next":
                fr = ion(b1, k + 1) + ion(y0, L - k - 1); ag = ion(b0, k + 1) + ion(y1, L - k - 1)
            else:
                fr = ion(b0, k) + ion(y1, L - k); ag = ion(b1, k) + ion(y0, L - k)
            key = "none seen" if fr == ag == 0 else "both states seen" if fr == ag else "for Sage site" if fr > ag else "against"
            tab[(x["class"], side)][key] += 1
            tab[(x["class"], side)]["n"] += 1
for (c, side), t in sorted(tab.items()):
    if c[0] in "MPW" and t["n"] >= 5:
        print(f"{c}\t{side}\tn={t['n']}\t" + "\t".join(f"{k} {t[k]} ({100*t[k]/t['n']:.0f}%)" for k in ("for Sage site", "none seen", "both states seen", "against")))
