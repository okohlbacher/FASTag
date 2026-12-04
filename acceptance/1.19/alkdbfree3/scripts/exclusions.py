#!/usr/bin/env python3
"""Exclusion list for PREREG-alkdbfree3: every PXD named in a text file of the project (output/, the FASTag repo's
acceptance/, bench/, doc/, README, CHANGELOG, the bench harness), skipping pool-sized tables (> 1000 distinct PXDs:
candidate lists, not use); plus the 1.13 alknodb exclusion list and selection tables, the records read in this
wave, the mirror's data sets and the 1.12 development runs. usage: exclusions.py <out.txt> <extra list files...>"""
import os, re, sys
PX = re.compile(rb"PXD\d{6}")
ROOTS = ["/Users/kohlbach/AI/OpenMS/Tools/FASTag/output", "/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/FASTag/acceptance",
         "/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/FASTag/bench", "/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/FASTag/doc",
         "/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/bench-harness"]
FILES = ["/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/FASTag/README.md", "/Users/kohlbach/AI/OpenMS/Tools/FASTag/work/FASTag/CHANGELOG.md"]
# heldout3 is this round; the cached PRIDE records of earlier pools are pool hits, not uses (the read ones are
# named in truth.tsv / reading_sheet.txt, which are scanned)
SKIP_DIRS = {"node_modules", ".git", "heldout3", "records"}
out = set()
big = []
paths = list(FILES)
for r in ROOTS:
    for dp, dn, fn in os.walk(r):
        dn[:] = [d for d in dn if d not in SKIP_DIRS]
        for f in fn:
            if f.endswith((".md", ".tsv", ".txt", ".csv", ".json", ".py", ".yaml", ".yml", ".sh", ".log")):
                paths.append(os.path.join(dp, f))
for p in paths:
    try:
        if os.path.getsize(p) > 200_000_000:
            continue
        s = set(PX.findall(open(p, "rb").read()))
    except OSError:
        continue
    if len(s) > 1000:
        big.append((len(s), p))
        continue
    out |= {x.decode() for x in s}
for f in sys.argv[2:]:
    out |= {l.strip() for l in open(f) if re.fullmatch(r"PXD\d{6}", l.strip())}
open(sys.argv[1], "w").write("\n".join(sorted(out)) + "\n")
for n, p in big:
    print("skipped pool-sized file", n, p)
print(len(out), "excluded PXDs")
