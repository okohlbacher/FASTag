#!/usr/bin/env python3
"""For matched in-region single-modification samples: which sites share the best score with (or beat) Sage's site.
usage: tie_profile.py <dir with closed.psms.tsv + rescore_strict.tsv> ...  (or a 'dave' pair given as psms:rescore)"""
import csv, re, sys
from collections import Counter, defaultdict
csv.field_size_limit(1 << 30)
pairs = []
for a in sys.argv[1:]:
    p, r = a.split(":") if ":" in a else (a + "/closed.psms.tsv", a + "/rescore_strict.tsv")
    pairs.append((p, r))
tab = defaultdict(Counter)
for pf, rf in pairs:
    rs = {r["spectrum"]: r for r in csv.DictReader(open(rf), delimiter="\t")}
    for r in csv.DictReader(open(pf), delimiter="\t"):
        o = r.get("outcome", "")
        if not o or o in ("not sampled", "other peptide or shift", "site outside region"):
            continue
        x = rs.get(r["scan"])
        if not x:
            continue
        cls = r["class"]
        k = int(r["site"]) - 1
        sc = {}
        for s in x["sites"].split(";"):
            m = re.match(r"([A-Z])(\d+):(\d+)", s)
            sc[int(m.group(2)) - 1] = (m.group(1), int(m.group(3)))
        best = max(v for _, v in sc.values())
        top = {i for i, (_, v) in sc.items() if v == best}
        pep = x["peptide"]
        L = len(pep)
        t = tab[cls]
        t["n"] += 1
        lo, hi = (int(v) - 1 for v in x["region"].split("-"))
        t["region_len_sum"] += hi - lo + 1
        t["gap N-side"] += x["gap_side"] == "N"
        if k not in sc:
            continue
        mine = sc[k][1]
        if mine < best:
            t["site below best"] += 1
            continue
        if top == {k}:
            ev = best - max([v for i, (_, v) in sc.items() if i != k] or [0])
            t[f"unique, lead {min(ev, 2)}{'+' if ev >= 2 else ''}"] += 1
            continue
        t["tied"] += 1
        if k + 1 in top: t["tied with next residue"] += 1
        if k - 1 in top: t["tied with previous residue"] += 1
        if not ({k - 1, k + 1} & top): t["tied, not with a neighbour"] += 1
        t["tied set size sum"] += len(top)
for cls in sorted(tab):
    t = tab[cls]
    n = t["n"]
    keys = ["unique, lead 2+", "unique, lead 1", "tied", "tied with next residue", "tied with previous residue",
            "tied, not with a neighbour", "site below best"]
    print(cls, n, "mean region", round(t["region_len_sum"] / n, 1), "| N-side", t["gap N-side"], "|",
          "; ".join(f"{k} {t[k]}" for k in keys), "| mean tied set", round(t["tied set size sum"] / max(t["tied"], 1), 1))
