#!/usr/bin/env python3
"""alkdbfree3: seeded draw order per class of the held-out candidates and a reading sheet (record sentences that name a
reduction / alkylation step or a cysteine / fixed modification), for the truth reading before the freeze.
usage: draw.py <candidates.tsv> <records dir> <out_draw.tsv> <out_sheet.txt> <n per class to read>"""
import csv, json, random, re, sys
from pathlib import Path
SEED = "fastag-alkdbfree3:heldout:2026-12-04"
KEY = re.compile(r"alkylat|reduc|iodoacet|chloroacet|acrylamide|propionamide|ethylmaleimide|\bNEM\b|MMTS|"
                 r"thiosulfonate|carbamidomethyl|fixed modif|static modif|cystein|not reduced|without reduc", re.I)
# alkdbfree3: (1) records the prescreen put OUT for lack of an alkylation statement but that mention
# N-ethylmaleimide / NEM are NEM candidates for the reader (eligible only when the reader finds NEM is the cysteine
# alkylation of the sample preparation); (2) per class the projects whose PRIDE instrument list names an instrument
# whose MS2 is always high-resolution (Q Exactive, Exploris, Astral) are drawn first, then the others (each part a
# seeded shuffle): in alkdbfree2 most non-qualifying files were ion-trap MS2 of Fusion / Lumos / Eclipse projects.
HRMS2 = re.compile(r"Q Exactive|Exploris|Astral", re.I)
NEMX = re.compile(r"ethyl ?maleimide|\bNEM\b", re.I)
rows = []
for r in csv.DictReader(open(sys.argv[1]), delimiter="\t"):
    if r["class"] in ("CAM", "PROP", "NEM", "MMTS", "NONE"):
        rows.append(r)
    elif r["class"] == "OUT" and r["rule"] == "no_statement":
        rec = json.loads((Path(sys.argv[2]) / f"{r['pxd']}.json").read_text())
        if NEMX.search((rec.get("sampleProcessingProtocol") or "") + " " + (rec.get("dataProcessingProtocol") or "")):
            rows.append(dict(r, **{"class": "NEM", "rule": "nem_mention_no_statement"}))
n = int(sys.argv[5])
by = {}
for r in sorted(rows, key=lambda r: r["pxd"]):
    by.setdefault(r["class"], []).append(r)
with open(sys.argv[3], "w") as d, open(sys.argv[4], "w") as s:
    d.write("class\tdraw_rank\tpxd\n")
    for cls in sorted(by):
        hi = [r for r in by[cls] if HRMS2.search(r["instruments"] or "")]
        lo = [r for r in by[cls] if not HRMS2.search(r["instruments"] or "")]
        random.Random(f"{SEED}:{cls}").shuffle(hi)  # one seed per class: a class's order does not depend on the others
        random.Random(f"{SEED}:{cls}:other").shuffle(lo)
        lst = hi + lo
        for i, r in enumerate(lst, 1):
            d.write(f"{cls}\t{i}\t{r['pxd']}\n")
            if i > n:
                continue
            rec = json.loads((Path(sys.argv[2]) / f"{r['pxd']}.json").read_text())
            text = (rec.get("sampleProcessingProtocol") or "") + " || " + (rec.get("dataProcessingProtocol") or "")
            sents = [x.strip() for x in re.split(r"(?<=[.;])\s+", text) if KEY.search(x)]
            s.write(f"=== {cls} #{i} {r['pxd']} | {rec.get('title','')[:100]} | {r['instruments'][:60]} | {r['rule']}\n")
            for x in sents[:8]:
                s.write("   " + x[:300] + "\n")
