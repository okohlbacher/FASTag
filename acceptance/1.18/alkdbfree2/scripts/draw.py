#!/usr/bin/env python3
"""Seeded draw order per class of the held-out candidates and a reading sheet (record sentences that name a
reduction / alkylation step or a cysteine / fixed modification), for the truth reading before the freeze.
usage: draw.py <candidates.tsv> <records dir> <out_draw.tsv> <out_sheet.txt> <n per class to read>"""
import csv, json, random, re, sys
from pathlib import Path
SEED = "fastag-alkdbfree2:heldout:2026-12-02"
KEY = re.compile(r"alkylat|reduc|iodoacet|chloroacet|acrylamide|propionamide|ethylmaleimide|\bNEM\b|MMTS|"
                 r"thiosulfonate|carbamidomethyl|fixed modif|static modif|cystein|not reduced|without reduc", re.I)
rows = [r for r in csv.DictReader(open(sys.argv[1]), delimiter="\t") if r["class"] in
        ("CAM", "PROP", "NEM", "MMTS", "IAC", "NONE")]
n = int(sys.argv[5])
by = {}
for r in sorted(rows, key=lambda r: r["pxd"]):
    by.setdefault(r["class"], []).append(r)
with open(sys.argv[3], "w") as d, open(sys.argv[4], "w") as s:
    d.write("class\tdraw_rank\tpxd\n")
    for cls in sorted(by):
        lst = by[cls][:]
        random.Random(f"{SEED}:{cls}").shuffle(lst)  # one seed per class: a class's order does not depend on the others
        for i, r in enumerate(lst, 1):
            d.write(f"{cls}\t{i}\t{r['pxd']}\n")
            if i > n:
                continue
            rec = json.loads((Path(sys.argv[2]) / f"{r['pxd']}.json").read_text())
            text = (rec.get("sampleProcessingProtocol") or "") + " || " + (rec.get("dataProcessingProtocol") or "")
            sents = [x.strip() for x in re.split(r"(?<=[.;])\s+", text) if KEY.search(x)]
            s.write(f"=== {cls} #{i} {r['pxd']} | {rec.get('title','')[:100]} | {r['instruments'][:60]}\n")
            for x in sents[:8]:
                s.write("   " + x[:300] + "\n")
